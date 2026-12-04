/**
 * @file ocrengine.cpp
 * @brief PP-OCR 检测 + 识别引擎实现。
 */
#include "ocrengine.h"

#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <map>
#include <utility>

namespace {

constexpr int DET_LIMIT_SIDE = 960;
constexpr int DET_MIN_SIZE = 3;
constexpr int DET_MAX_CANDIDATES = 1000;
constexpr float DET_THRESH = 0.3f;
constexpr float DET_BOX_THRESH = 0.6f;
constexpr float DET_UNCLIP_RATIO = 1.5f;

// 小于该长边的图片（标签特写等）先放大到 960 再检测，否则文字会被压扁漏检
constexpr int WORK_MIN_SIDE = 960;
constexpr double WORK_CLAHE_CLIP = 4.0;
// 同一行的相邻框合并，间距不超过行高的这个比例
constexpr float MERGE_GAP_RATIO = 0.8f;

constexpr int REC_IMAGE_HEIGHT = 48;
constexpr int REC_IMAGE_WIDTH = 320;
constexpr float REC_MIN_SCORE = 0.5f;
constexpr float REC_NORMALIZE_SCALE = 1.0f / 127.5f;
constexpr float REC_NORMALIZE_OFFSET = -1.0f;

// 输出框过滤：高度必须大于 20px，宽度必须大于高度的 2 倍（原图像素）
constexpr float MIN_BOX_HEIGHT = 20.0f;
constexpr float MIN_BOX_ASPECT_RATIO = 2.0f;

// 词典约束 CTC 束搜索
constexpr int LEXICON_BEAM_SIZE = 16;
constexpr double BEAM_CHAR_THRESHOLD = 1e-6;

// 只输出英文字母、数字和空格；中文、emoji、标点等类别按 blank 处理
constexpr bool ASCII_ALNUM_ONLY = true;

/**
 * @brief 判断字符是否允许输出（ASCII 字母、数字、空格）。
 */
bool IsAllowedCharacter(const std::string& characterRef)
{
    if (!ASCII_ALNUM_ONLY) {
        return true;
    }
    if (characterRef.size() != 1) {  // 中文/emoji 为多字节 UTF-8
        return false;
    }
    const unsigned char code = static_cast<unsigned char>(characterRef[0]);
    return (code >= '0' && code <= '9') || (code >= 'A' && code <= 'Z') ||
           (code >= 'a' && code <= 'z') || code == ' ';
}

/**
 * @brief 在 blank 与允许字符中取概率最大的类别。
 */
int BestAllowedIndex(const float* rowPtr, int classCount,
                     const std::vector<std::string>& charactersRef)
{
    int bestIndex = 0;  // blank
    float bestScore = rowPtr[0];
    for (int index = 1; index < classCount; ++index) {
        if (index >= int(charactersRef.size()) ||
            !IsAllowedCharacter(charactersRef[size_t(index)])) {
            continue;
        }
        if (rowPtr[index] > bestScore) {
            bestScore = rowPtr[index];
            bestIndex = index;
        }
    }
    return bestIndex;
}

const float DET_MEANS[3] = {0.485f, 0.456f, 0.406f};
const float DET_STDS[3] = {0.229f, 0.224f, 0.225f};

/**
 * @brief 求四边形在分割图上的平均概率（DB box_score）。
 */
float ComputeBoxScore(const cv::Mat& predRef, const cv::Point2f points[4])
{
    const int cols = predRef.cols;
    const int rows = predRef.rows;
    int xMin = cols - 1;
    int xMax = 0;
    int yMin = rows - 1;
    int yMax = 0;
    for (int i = 0; i < 4; ++i) {
        const int x = std::clamp(int(std::floor(points[i].x)), 0, cols - 1);
        const int y = std::clamp(int(std::floor(points[i].y)), 0, rows - 1);
        xMin = std::min(xMin, x);
        xMax = std::max(xMax, x);
        yMin = std::min(yMin, y);
        yMax = std::max(yMax, y);
    }
    const int width = xMax - xMin + 1;
    const int height = yMax - yMin + 1;
    if (width <= 0 || height <= 0) {
        return 0.0f;
    }
    cv::Mat mask = cv::Mat::zeros(height, width, CV_8UC1);
    std::vector<cv::Point> shifted;
    shifted.reserve(4);
    for (int i = 0; i < 4; ++i) {
        shifted.emplace_back(std::clamp(int(std::floor(points[i].x)), 0, cols - 1) - xMin,
                             std::clamp(int(std::floor(points[i].y)), 0, rows - 1) - yMin);
    }
    cv::fillPoly(mask, std::vector<std::vector<cv::Point>>{shifted}, cv::Scalar(1));
    const cv::Mat region = predRef(cv::Rect(xMin, yMin, width, height));
    return float(cv::mean(region, mask)[0]);
}

/**
 * @brief 近似 PaddleOCR 的 pyclipper unclip：按面积/周长外扩。
 */
cv::RotatedRect UnclipRect(const cv::RotatedRect& rectRef, float unclipRatio)
{
    const float width = rectRef.size.width;
    const float height = rectRef.size.height;
    if (width <= 1.0f || height <= 1.0f) {
        return rectRef;
    }
    const float distance = width * height * unclipRatio / (2.0f * (width + height));
    return cv::RotatedRect(rectRef.center,
                           cv::Size2f(width + 2.0f * distance, height + 2.0f * distance),
                           rectRef.angle);
}

/**
 * @brief 把四个点排成左上、右上、右下、左下。
 */
std::vector<cv::Point2f> OrderPoints(const cv::Point2f points[4])
{
    int topLeft = 0;
    int topRight = 0;
    int bottomRight = 0;
    int bottomLeft = 0;
    float minSum = points[0].x + points[0].y;
    float maxSum = minSum;
    float minDiff = points[0].y - points[0].x;
    float maxDiff = minDiff;
    for (int i = 1; i < 4; ++i) {
        const float sum = points[i].x + points[i].y;
        const float diff = points[i].y - points[i].x;
        if (sum < minSum) {
            minSum = sum;
            topLeft = i;
        }
        if (sum > maxSum) {
            maxSum = sum;
            bottomRight = i;
        }
        if (diff < minDiff) {
            minDiff = diff;
            topRight = i;
        }
        if (diff > maxDiff) {
            maxDiff = diff;
            bottomLeft = i;
        }
    }
    return {points[topLeft], points[topRight], points[bottomRight], points[bottomLeft]};
}

/**
 * @brief 按从上到下、从左到右排序文本框。
 */
void SortBoxes(std::vector<std::vector<cv::Point2f>>& boxesRef)
{
    std::sort(boxesRef.begin(), boxesRef.end(),
              [](const std::vector<cv::Point2f>& lhsRef,
                 const std::vector<cv::Point2f>& rhsRef) {
                  float lhsY = 0.0f;
                  float rhsY = 0.0f;
                  float lhsX = 1e9f;
                  float rhsX = 1e9f;
                  for (const cv::Point2f& pointRef : lhsRef) {
                      lhsY += pointRef.y;
                      lhsX = std::min(lhsX, pointRef.x);
                  }
                  for (const cv::Point2f& pointRef : rhsRef) {
                      rhsY += pointRef.y;
                      rhsX = std::min(rhsX, pointRef.x);
                  }
                  lhsY /= float(lhsRef.size());
                  rhsY /= float(rhsRef.size());
                  if (std::fabs(lhsY - rhsY) > 10.0f) {
                      return lhsY < rhsY;
                  }
                  return lhsX < rhsX;
              });
}

/**
 * @brief 输出框过滤：高度 > MIN_BOX_HEIGHT 且宽度 > MIN_BOX_ASPECT_RATIO 倍高度
 *        （按原图坐标判断）。
 */
bool IsBoxAccepted(const std::vector<cv::Point2f>& pointsRef, double scaleX,
                   double scaleY)
{
    if (pointsRef.empty() || scaleX <= 0.0 || scaleY <= 0.0) {
        return false;
    }
    float minX = pointsRef[0].x / float(scaleX);
    float maxX = minX;
    float minY = pointsRef[0].y / float(scaleY);
    float maxY = minY;
    for (const cv::Point2f& pointRef : pointsRef) {
        const float x = pointRef.x / float(scaleX);
        const float y = pointRef.y / float(scaleY);
        minX = std::min(minX, x);
        maxX = std::max(maxX, x);
        minY = std::min(minY, y);
        maxY = std::max(maxY, y);
    }
    const float width = maxX - minX;
    const float height = maxY - minY;
    return height > MIN_BOX_HEIGHT && width > MIN_BOX_ASPECT_RATIO * height;
}

/**
 * @brief 识别结果是否只含一个可见字符（空格不计），用于过滤误检碎片。
 */
bool IsSingleCharacterText(const std::string& textRef)
{
    std::size_t visibleCount = 0;
    for (const char character : textRef) {
        if (character != ' ') {
            ++visibleCount;
        }
    }
    return visibleCount <= 1;
}

/**
 * @brief 对比度受限直方图均衡，增强低对比度标签（如黄底白字）。
 */
cv::Mat ApplyClahe(const cv::Mat& imageRef, double clipLimit)
{
    cv::Mat lab;
    cv::cvtColor(imageRef, lab, cv::COLOR_BGR2Lab);
    std::vector<cv::Mat> channels;
    cv::split(lab, channels);
    cv::Ptr<cv::CLAHE> clahePtr =
        cv::createCLAHE(clipLimit, cv::Size(8, 8));
    clahePtr->apply(channels[0], channels[0]);
    cv::merge(channels, lab);
    cv::Mat enhanced;
    cv::cvtColor(lab, enhanced, cv::COLOR_Lab2BGR);
    return enhanced;
}

/**
 * @brief 一个待识别的目标：单个四边形，或同一行多个框合并后的矩形。
 */
struct OcrTarget {
    std::vector<cv::Point2f> points;  ///< 工作图坐标，顺序左上、右上、右下、左下。
    cv::Rect2f rect;                  ///< 合并目标的矩形区域。
    bool isRect = false;              ///< true 表示按矩形裁剪。
};

/**
 * @brief 把同一行且间距很小的框合并成一个目标，避免文字被拆碎。
 */
std::vector<OcrTarget> BuildTargets(
    const std::vector<std::vector<cv::Point2f>>& boxesRef)
{
    struct Item {
        cv::Rect2f box;
        float centerY = 0.0f;
        float height = 0.0f;
    };

    std::vector<Item> items;
    items.reserve(boxesRef.size());
    for (const std::vector<cv::Point2f>& pointsRef : boxesRef) {
        if (pointsRef.size() != 4) {
            continue;
        }
        float minX = pointsRef[0].x;
        float maxX = pointsRef[0].x;
        float minY = pointsRef[0].y;
        float maxY = pointsRef[0].y;
        for (const cv::Point2f& pointRef : pointsRef) {
            minX = std::min(minX, pointRef.x);
            maxX = std::max(maxX, pointRef.x);
            minY = std::min(minY, pointRef.y);
            maxY = std::max(maxY, pointRef.y);
        }
        Item item;
        item.box = cv::Rect2f(minX, minY, maxX - minX, maxY - minY);
        item.centerY = (minY + maxY) * 0.5f;
        item.height = maxY - minY;
        items.push_back(item);
    }
    if (items.empty()) {
        return {};
    }

    // 按行聚类：垂直重叠超过较矮框的一半才算同一行，只合并横向文本
    std::vector<std::vector<int>> lines;
    std::vector<char> used(items.size(), 0);
    for (size_t i = 0; i < items.size(); ++i) {
        if (used[i]) {
            continue;
        }
        std::vector<int> line{int(i)};
        used[i] = 1;
        bool isAdded = true;
        while (isAdded) {
            isAdded = false;
            for (size_t j = 0; j < items.size(); ++j) {
                if (used[j]) {
                    continue;
                }
                for (int memberIndex : line) {
                    const Item& memberRef = items[size_t(memberIndex)];
                    const Item& candidateRef = items[j];
                    if (memberRef.box.width < memberRef.box.height ||
                        candidateRef.box.width < candidateRef.box.height) {
                        continue;
                    }
                    const float overlap = std::min(memberRef.box.y + memberRef.box.height,
                                                   candidateRef.box.y + candidateRef.box.height) -
                                          std::max(memberRef.box.y, candidateRef.box.y);
                    if (overlap <= 0.5f * std::min(memberRef.height, candidateRef.height)) {
                        continue;
                    }
                    if (std::fabs(memberRef.centerY - candidateRef.centerY) >
                        0.5f * std::max(memberRef.height, candidateRef.height)) {
                        continue;
                    }
                    line.push_back(int(j));
                    used[j] = 1;
                    isAdded = true;
                    break;
                }
            }
        }
        lines.push_back(line);
    }

    // 行内按 x 排序，间隔小于 0.8 行高的框合并
    std::vector<OcrTarget> targets;
    for (std::vector<int>& lineRef : lines) {
        std::sort(lineRef.begin(), lineRef.end(),
                  [&items](int lhs, int rhs) {
                      return items[size_t(lhs)].box.x < items[size_t(rhs)].box.x;
                  });
        float lineHeight = 0.0f;
        for (int memberIndex : lineRef) {
            lineHeight = std::max(lineHeight, items[size_t(memberIndex)].height);
        }
        cv::Rect2f current = items[size_t(lineRef.front())].box;
        int groupStart = lineRef.front();
        int memberCount = 1;
        auto flushTarget = [&]() {
            OcrTarget target;
            if (memberCount == 1) {
                target.points = boxesRef[size_t(groupStart)];
            } else {
                target.rect = current;
                target.isRect = true;
                target.points = {cv::Point2f(current.x, current.y),
                                 cv::Point2f(current.x + current.width, current.y),
                                 cv::Point2f(current.x + current.width,
                                             current.y + current.height),
                                 cv::Point2f(current.x, current.y + current.height)};
            }
            targets.push_back(target);
        };

        for (size_t k = 1; k < lineRef.size(); ++k) {
            const Item& itemRef = items[size_t(lineRef[k])];
            const float gap = itemRef.box.x - (current.x + current.width);
            if (gap <= MERGE_GAP_RATIO * lineHeight) {
                const float right = std::max(current.x + current.width,
                                             itemRef.box.x + itemRef.box.width);
                const float bottom = std::max(current.y + current.height,
                                              itemRef.box.y + itemRef.box.height);
                current.x = std::min(current.x, itemRef.box.x);
                current.y = std::min(current.y, itemRef.box.y);
                current.width = right - current.x;
                current.height = bottom - current.y;
                ++memberCount;
            } else {
                flushTarget();
                groupStart = lineRef[k];
                current = itemRef.box;
                memberCount = 1;
            }
        }
        flushTarget();
    }
    return targets;
}

/**
 * @brief 仅把 ASCII 小写字母转成大写，用于词典匹配。
 */
std::string ToUpperAscii(const std::string& textRef)
{
    std::string result = textRef;
    for (char& characterRef : result) {
        if (characterRef >= 'a' && characterRef <= 'z') {
            characterRef = char(characterRef - 'a' + 'A');
        }
    }
    return result;
}

/**
 * @brief 判断 textRef 从 pos 开始能否由词典词（允许空格）完整覆盖；
 *        pos 之后是某个词的前缀时也算合法（束搜索的中间状态）。
 */
bool MatchLexiconFrom(const std::string& textRef, size_t pos,
                      const std::vector<std::string>& wordsRef,
                      std::vector<int>& memoRef)
{
    if (pos >= textRef.size()) {
        return true;
    }
    if (memoRef[pos] != -1) {
        return memoRef[pos] != 0;
    }
    if (textRef[pos] == ' ') {
        if (MatchLexiconFrom(textRef, pos + 1, wordsRef, memoRef)) {
            memoRef[pos] = 1;
            return true;
        }
    }
    for (const std::string& wordRef : wordsRef) {
        if (wordRef.size() <= textRef.size() - pos &&
            textRef.compare(pos, wordRef.size(), wordRef) == 0 &&
            MatchLexiconFrom(textRef, pos + wordRef.size(), wordsRef, memoRef)) {
            memoRef[pos] = 1;
            return true;
        }
    }
    for (const std::string& wordRef : wordsRef) {
        const size_t remain = textRef.size() - pos;
        if (remain <= wordRef.size() &&
            wordRef.compare(0, remain, textRef, pos, remain) == 0) {
            memoRef[pos] = 1;
            return true;
        }
    }
    memoRef[pos] = 0;
    return false;
}

/**
 * @brief 判断当前已解码文本是否是“词典词串联”的合法前缀。
 */
bool IsLexiconPrefix(const std::string& textRef,
                     const std::vector<std::string>& wordsRef)
{
    std::vector<int> memo(textRef.size() + 1, -1);
    return MatchLexiconFrom(textRef, 0, wordsRef, memo);
}

/**
 * @brief 词典约束束搜索中的一个候选前缀。
 */
struct LexiconBeam {
    std::vector<int> prefix;  ///< CTC 折叠后的字符索引序列。
    double pBlank = 0.0;      ///< 以 blank 结尾的概率。
    double pNonBlank = 0.0;   ///< 以非 blank 结尾的概率。
};

}  // namespace

bool OcrEngine::Load(const std::string& detModelPathRef,
                     const std::string& recModelPathRef,
                     const std::string& dictPathRef,
                     std::string* errorPtr)
{
    try {
        m_detNet = cv::dnn::readNetFromONNX(detModelPathRef);
        m_recNet = cv::dnn::readNetFromONNX(recModelPathRef);
    } catch (const cv::Exception& exceptionRef) {
        if (errorPtr != nullptr) {
            *errorPtr = exceptionRef.what();
        }
        return false;
    }

    std::ifstream dictStream(dictPathRef);
    if (!dictStream.is_open()) {
        if (errorPtr != nullptr) {
            *errorPtr = "无法打开字符表: " + dictPathRef;
        }
        return false;
    }
    std::vector<std::string> characters;
    characters.emplace_back("");  // 索引 0 为 CTC blank
    std::string line;
    while (std::getline(dictStream, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        characters.push_back(line);
    }
    if (characters.size() < 2) {
        if (errorPtr != nullptr) {
            *errorPtr = "字符表为空: " + dictPathRef;
        }
        return false;
    }
    // PaddleOCR 的 use_space_char：字典之后追加一个空格
    characters.emplace_back(" ");
    m_characters = std::move(characters);
    LoadLexicon(dictPathRef);
    m_isLoaded = true;
    return true;
}

std::size_t OcrEngine::LexiconSize() const
{
    return m_lexicon.size();
}

OcrResult OcrEngine::Run(const cv::Mat& imageRef)
{
    OcrResult result;
    if (!m_isLoaded || imageRef.empty()) {
        return result;
    }

    // 小图（标签特写）先增强对比度并放大到 960 长边，避免文字被压扁而漏检
    cv::Mat work = imageRef;
    const int longSide = std::max(imageRef.cols, imageRef.rows);
    if (longSide < WORK_MIN_SIDE) {
        work = ApplyClahe(imageRef, WORK_CLAHE_CLIP);
        const double scale = double(WORK_MIN_SIDE) / double(longSide);
        cv::resize(work, work, cv::Size(), scale, scale, cv::INTER_CUBIC);
    }
    const double scaleX = double(work.cols) / double(imageRef.cols);
    const double scaleY = double(work.rows) / double(imageRef.rows);

    std::vector<std::vector<cv::Point2f>> boxes = DetectBoxes(work);
    SortBoxes(boxes);
    const std::vector<OcrTarget> targets = BuildTargets(boxes);

    for (const OcrTarget& targetRef : targets) {
        // 输出框过滤：只保留高度 > MIN_BOX_HEIGHT 且宽度 > MIN_BOX_ASPECT_RATIO
        // 倍高度的横向文本框
        if (!IsBoxAccepted(targetRef.points, scaleX, scaleY)) {
            continue;
        }
        cv::Mat crop;
        if (targetRef.isRect) {
            const cv::Rect safe = cv::Rect(int(std::round(targetRef.rect.x)),
                                           int(std::round(targetRef.rect.y)),
                                           int(std::round(targetRef.rect.width)),
                                           int(std::round(targetRef.rect.height))) &
                                  cv::Rect(0, 0, work.cols, work.rows);
            if (safe.width < 2 || safe.height < 2) {
                continue;
            }
            crop = work(safe).clone();
        } else {
            crop = CropRotated(work, targetRef.points);
        }
        if (crop.empty()) {
            continue;
        }

        float confidence = 0.0f;
        const std::string text = RecognizeCrop(crop, confidence);
        if (text.empty() || confidence < REC_MIN_SCORE ||
            IsSingleCharacterText(text)) {
            continue;
        }

        OcrBox box;
        box.text = text;
        box.confidence = confidence;
        box.points.reserve(targetRef.points.size());
        for (const cv::Point2f& pointRef : targetRef.points) {
            box.points.emplace_back(
                std::clamp(pointRef.x / float(scaleX), 0.0f, float(imageRef.cols - 1)),
                std::clamp(pointRef.y / float(scaleY), 0.0f, float(imageRef.rows - 1)));
        }
        result.boxes.push_back(box);
    }
    result.annotated = DrawResult(imageRef, result.boxes);
    return result;
}

std::vector<std::vector<cv::Point2f>> OcrEngine::DetectBoxes(const cv::Mat& imageRef)
{
    std::vector<std::vector<cv::Point2f>> boxes;
    const int imageHeight = imageRef.rows;
    const int imageWidth = imageRef.cols;
    const float longSide = float(std::max(imageHeight, imageWidth));
    const double ratio = longSide > DET_LIMIT_SIDE ? DET_LIMIT_SIDE / double(longSide) : 1.0;
    const int resizeHeight =
        std::max(32, int(std::round(imageHeight * ratio / 32.0)) * 32);
    const int resizeWidth =
        std::max(32, int(std::round(imageWidth * ratio / 32.0)) * 32);

    cv::Mat resized;
    cv::resize(imageRef, resized, cv::Size(resizeWidth, resizeHeight));

    cv::Mat normalized;
    resized.convertTo(normalized, CV_32FC3, 1.0 / 255.0);
    std::vector<cv::Mat> channels;
    cv::split(normalized, channels);
    for (int i = 0; i < 3; ++i) {
        channels[i] = (channels[i] - DET_MEANS[i]) / DET_STDS[i];
    }
    cv::merge(channels, normalized);

    const cv::Mat blob = cv::dnn::blobFromImage(normalized);
    m_detNet.setInput(blob);
    cv::Mat output = m_detNet.forward();
    if (output.dims != 4 || output.size[1] != 1) {
        return boxes;
    }
    const int outputHeight = output.size[2];
    const int outputWidth = output.size[3];
    cv::Mat pred = output.reshape(1, outputHeight);

    cv::Mat bitmap;
    cv::compare(pred, DET_THRESH, bitmap, cv::CMP_GT);
    std::vector<std::vector<cv::Point>> contours;
    cv::findContours(bitmap, contours, cv::RETR_LIST, cv::CHAIN_APPROX_SIMPLE);

    const float ratioHeight = float(resizeHeight) / float(imageHeight);
    const float ratioWidth = float(resizeWidth) / float(imageWidth);
    const size_t candidateCount = std::min(contours.size(), size_t(DET_MAX_CANDIDATES));
    boxes.reserve(candidateCount);
    for (size_t i = 0; i < candidateCount; ++i) {
        if (contours[i].size() < 4) {
            continue;
        }
        const cv::RotatedRect rect = cv::minAreaRect(contours[i]);
        if (std::min(rect.size.width, rect.size.height) < DET_MIN_SIZE) {
            continue;
        }
        std::vector<cv::Point2f> rectPoints(4);
        rect.points(rectPoints.data());
        for (cv::Point2f& pointRef : rectPoints) {
            pointRef.x = std::clamp(pointRef.x, 0.0f, float(outputWidth - 1));
            pointRef.y = std::clamp(pointRef.y, 0.0f, float(outputHeight - 1));
        }
        if (ComputeBoxScore(pred, rectPoints.data()) < DET_BOX_THRESH) {
            continue;
        }
        const cv::RotatedRect expanded = UnclipRect(rect, DET_UNCLIP_RATIO);
        if (std::min(expanded.size.width, expanded.size.height) < DET_MIN_SIZE + 2) {
            continue;
        }
        std::vector<cv::Point2f> expandedPoints(4);
        expanded.points(expandedPoints.data());
        for (cv::Point2f& pointRef : expandedPoints) {
            pointRef.x /= ratioWidth;
            pointRef.y /= ratioHeight;
        }
        boxes.push_back(OrderPoints(expandedPoints.data()));
    }
    return boxes;
}

cv::Mat OcrEngine::CropRotated(const cv::Mat& imageRef,
                               const std::vector<cv::Point2f>& pointsRef)
{
    if (pointsRef.size() != 4) {
        return {};
    }
    const float cropWidth =
        std::max(cv::norm(pointsRef[0] - pointsRef[1]),
                 cv::norm(pointsRef[2] - pointsRef[3]));
    const float cropHeight =
        std::max(cv::norm(pointsRef[0] - pointsRef[3]),
                 cv::norm(pointsRef[1] - pointsRef[2]));
    if (cropWidth < 2.0f || cropHeight < 2.0f) {
        return {};
    }
    const cv::Point2f destination[4] = {cv::Point2f(0.0f, 0.0f),
                                        cv::Point2f(cropWidth, 0.0f),
                                        cv::Point2f(cropWidth, cropHeight),
                                        cv::Point2f(0.0f, cropHeight)};
    const cv::Mat transform = cv::getPerspectiveTransform(pointsRef.data(), destination);
    cv::Mat crop;
    cv::warpPerspective(imageRef, crop, transform,
                        cv::Size(int(cropWidth), int(cropHeight)),
                        cv::INTER_CUBIC, cv::BORDER_REPLICATE);
    return crop;
}

std::string OcrEngine::RecognizeCrop(const cv::Mat& cropRef, float& confidenceRef)
{
    confidenceRef = 0.0f;
    if (cropRef.empty()) {
        return {};
    }
    const float ratio = float(REC_IMAGE_HEIGHT) / float(cropRef.rows);
    int resizedWidth = int(std::ceil(cropRef.cols * ratio));
    resizedWidth = std::clamp(resizedWidth, 1, REC_IMAGE_WIDTH);

    cv::Mat resized;
    cv::resize(cropRef, resized, cv::Size(resizedWidth, REC_IMAGE_HEIGHT));

    cv::Mat canvas = cv::Mat::zeros(REC_IMAGE_HEIGHT, REC_IMAGE_WIDTH, CV_32FC3);
    cv::Mat target = canvas(cv::Rect(0, 0, resizedWidth, REC_IMAGE_HEIGHT));
    resized.convertTo(target, CV_32FC3, REC_NORMALIZE_SCALE, REC_NORMALIZE_OFFSET);

    const cv::Mat blob = cv::dnn::blobFromImage(canvas);
    m_recNet.setInput(blob);
    cv::Mat output = m_recNet.forward();
    if (output.dims != 3) {
        return {};
    }
    const int stepCount = output.size[1];
    const int classCount = output.size[2];
    const cv::Mat probs = output.reshape(1, stepCount);

    double scoreSum = 0.0;
    for (int step = 0; step < stepCount; ++step) {
        const float* rowPtr = probs.ptr<float>(step);
        const int bestIndex = BestAllowedIndex(rowPtr, classCount, m_characters);
        scoreSum += rowPtr[bestIndex];
    }
    confidenceRef = stepCount > 0 ? float(scoreSum / stepCount) : 0.0f;

    if (m_lexicon.empty()) {
        return DecodeGreedy(probs, stepCount, classCount);
    }
    std::string text = DecodeConstrained(probs, stepCount, classCount);
    if (text.empty()) {
        // 词典无法覆盖时退回自由解码
        return DecodeGreedy(probs, stepCount, classCount);
    }
    return ToUpperAscii(text);
}

std::string OcrEngine::DecodeGreedy(const cv::Mat& probsRef, int stepCount,
                                    int classCount) const
{
    std::string text;
    int previousIndex = 0;
    for (int step = 0; step < stepCount; ++step) {
        const float* rowPtr = probsRef.ptr<float>(step);
        const int bestIndex = BestAllowedIndex(rowPtr, classCount, m_characters);
        if (bestIndex != 0 && bestIndex != previousIndex &&
            bestIndex < int(m_characters.size())) {
            text += m_characters[size_t(bestIndex)];
        }
        previousIndex = bestIndex;
    }
    return text;
}

std::string OcrEngine::DecodeConstrained(const cv::Mat& probsRef, int stepCount,
                                         int classCount) const
{
    std::vector<LexiconBeam> beams;
    LexiconBeam start;
    start.pBlank = 1.0;
    beams.push_back(start);

    for (int step = 0; step < stepCount; ++step) {
        const float* rowPtr = probsRef.ptr<float>(step);
        std::map<std::vector<int>, std::pair<double, double>> nextBeams;
        for (const LexiconBeam& beamRef : beams) {
            const double total = beamRef.pBlank + beamRef.pNonBlank;
            if (total <= 0.0) {
                continue;
            }
            nextBeams[beamRef.prefix].first += total * rowPtr[0];
            const int lastIndex = beamRef.prefix.empty() ? -1 : beamRef.prefix.back();
            for (int classIndex = 1; classIndex < classCount; ++classIndex) {
                if (classIndex >= int(m_characters.size()) ||
                    !IsAllowedCharacter(m_characters[size_t(classIndex)])) {
                    continue;
                }
                const double probability = rowPtr[classIndex];
                if (probability < BEAM_CHAR_THRESHOLD) {
                    continue;
                }
                if (classIndex == lastIndex) {
                    nextBeams[beamRef.prefix].second += beamRef.pNonBlank * probability;
                    continue;
                }
                std::vector<int> extended = beamRef.prefix;
                extended.push_back(classIndex);
                if (!IsLexiconPrefix(ToUpperAscii(CharactersToText(extended)),
                                     m_lexicon)) {
                    continue;
                }
                nextBeams[extended].second += total * probability;
            }
        }
        if (nextBeams.empty()) {
            return {};
        }

        struct Entry {
            std::vector<int> prefix;
            double pBlank = 0.0;
            double pNonBlank = 0.0;
            double total = 0.0;
        };
        std::vector<Entry> entries;
        entries.reserve(nextBeams.size());
        for (const auto& beamRef : nextBeams) {
            Entry entry;
            entry.prefix = beamRef.first;
            entry.pBlank = beamRef.second.first;
            entry.pNonBlank = beamRef.second.second;
            entry.total = entry.pBlank + entry.pNonBlank;
            entries.push_back(std::move(entry));
        }
        const size_t keepCount = std::min(entries.size(), size_t(LEXICON_BEAM_SIZE));
        std::partial_sort(entries.begin(), entries.begin() + long(keepCount),
                          entries.end(),
                          [](const Entry& lhsRef, const Entry& rhsRef) {
                              return lhsRef.total > rhsRef.total;
                          });
        beams.clear();
        beams.reserve(keepCount);
        for (size_t i = 0; i < keepCount; ++i) {
            LexiconBeam beam;
            beam.prefix = std::move(entries[i].prefix);
            beam.pBlank = entries[i].pBlank;
            beam.pNonBlank = entries[i].pNonBlank;
            beams.push_back(std::move(beam));
        }
    }

    const LexiconBeam* bestPtr = nullptr;
    double bestTotal = -1.0;
    for (const LexiconBeam& beamRef : beams) {
        const double total = beamRef.pBlank + beamRef.pNonBlank;
        if (total > bestTotal) {
            bestTotal = total;
            bestPtr = &beamRef;
        }
    }
    if (bestPtr == nullptr || bestPtr->prefix.empty()) {
        return {};
    }
    return CharactersToText(bestPtr->prefix);
}

std::string OcrEngine::CharactersToText(const std::vector<int>& indicesRef) const
{
    std::string text;
    for (int index : indicesRef) {
        if (index > 0 && index < int(m_characters.size())) {
            text += m_characters[size_t(index)];
        }
    }
    return text;
}

void OcrEngine::LoadLexicon(const std::string& dictPathRef)
{
    m_lexicon.clear();
    const size_t separator = dictPathRef.find_last_of("/\\");
    const std::string directory =
        separator == std::string::npos ? std::string(".") : dictPathRef.substr(0, separator);
    std::ifstream stream(directory + "/lexicon.txt");
    if (!stream.is_open()) {
        return;
    }
    std::string line;
    while (std::getline(stream, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        const size_t first = line.find_first_not_of(" \t");
        if (first == std::string::npos) {
            continue;
        }
        const size_t last = line.find_last_not_of(" \t");
        line = line.substr(first, last - first + 1);
        if (line.empty() || line[0] == '#') {
            continue;
        }
        m_lexicon.push_back(ToUpperAscii(line));
    }
}

cv::Mat OcrEngine::DrawResult(const cv::Mat& imageRef,
                              const std::vector<OcrBox>& boxesRef)
{
    cv::Mat canvas = imageRef.clone();
    for (const OcrBox& boxRef : boxesRef) {
        std::vector<cv::Point> polygon;
        polygon.reserve(boxRef.points.size());
        for (const cv::Point2f& pointRef : boxRef.points) {
            polygon.emplace_back(int(std::round(pointRef.x)),
                                 int(std::round(pointRef.y)));
        }
        if (polygon.size() < 2) {
            continue;
        }
        cv::polylines(canvas, polygon, true, cv::Scalar(0, 0, 255), 2, cv::LINE_AA);
        if (boxRef.text.empty()) {
            continue;
        }

        int textTop = canvas.rows;
        int textLeft = canvas.cols;
        for (const cv::Point& pointRef : polygon) {
            textTop = std::min(textTop, pointRef.y);
            textLeft = std::min(textLeft, pointRef.x);
        }
        int baseline = 0;
        const double fontScale = 0.7;
        const int thickness = 2;
        const cv::Size textSize =
            cv::getTextSize(boxRef.text, cv::FONT_HERSHEY_SIMPLEX, fontScale,
                            thickness, &baseline);
        int labelTop = textTop - textSize.height - 6;
        if (labelTop < 0) {
            labelTop = textTop + 2;
        }
        textLeft = std::clamp(textLeft, 0, std::max(0, canvas.cols - textSize.width - 4));
        const cv::Rect labelRect(textLeft, labelTop, textSize.width + 4,
                                 textSize.height + 6);
        cv::rectangle(canvas, labelRect, cv::Scalar(0, 0, 0), cv::FILLED);
        cv::putText(canvas, boxRef.text,
                    cv::Point(textLeft + 2, labelTop + textSize.height + 1),
                    cv::FONT_HERSHEY_SIMPLEX, fontScale, cv::Scalar(0, 255, 0),
                    thickness, cv::LINE_AA);
    }
    return canvas;
}