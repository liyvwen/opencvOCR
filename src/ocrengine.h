/**
 * @file ocrengine.h
 * @brief PP-OCR 检测 + 识别引擎（基于 OpenCV DNN）。
 */
#pragma once

#include <opencv2/core.hpp>
#include <opencv2/dnn.hpp>

#include <cstddef>
#include <string>
#include <vector>

/**
 * @brief 一个文本框：四点坐标、识别文本和置信度。
 */
struct OcrBox {
    std::vector<cv::Point2f> points;  ///< 顺序为左上、右上、右下、左下（原图坐标）。
    std::string text;                 ///< 识别结果。
    float confidence = 0.0f;          ///< 平均字符置信度。
};

/**
 * @brief 单张图片的识别结果。
 */
struct OcrResult {
    std::vector<OcrBox> boxes;  ///< 过滤后的文本框。
    cv::Mat annotated;          ///< 画好框和文字的 BGR 图。
};

/**
 * @brief PP-OCRv4 文字检测（DB）+ 英文识别（CTC）引擎。
 */
class OcrEngine {
public:
    OcrEngine() = default;
    ~OcrEngine() = default;

    OcrEngine(const OcrEngine&) = delete;
    OcrEngine& operator=(const OcrEngine&) = delete;

    /**
     * @brief 加载检测模型、识别模型和字符表。
     * @param detModelPathRef 检测 ONNX 路径。
     * @param recModelPathRef 识别 ONNX 路径（输入固定 3x48x320）。
     * @param dictPathRef 字符表路径，每行一个字符。
     * @param errorPtr 失败时写入错误信息，可为空。
     * @return 全部加载成功返回 true。
     */
    bool Load(const std::string& detModelPathRef,
              const std::string& recModelPathRef,
              const std::string& dictPathRef,
              std::string* errorPtr = nullptr);

    /**
     * @brief 对一张 BGR 图片执行检测 + 识别。
     * @param imageRef 输入图片。
     * @return 识别结果，包含画框后的图片。
     */
    OcrResult Run(const cv::Mat& imageRef);

    /**
     * @brief 当前加载的词典词条数，0 表示未启用词典约束。
     */
    std::size_t LexiconSize() const;

    /**
     * @brief 在原图上绘制文本框和识别文字。
     * @param imageRef 原图。
     * @param boxesRef 文本框列表。
     * @return 标注后的图片。
     */
    static cv::Mat DrawResult(const cv::Mat& imageRef,
                              const std::vector<OcrBox>& boxesRef);

private:
    std::vector<std::vector<cv::Point2f>> DetectBoxes(const cv::Mat& imageRef);
    cv::Mat CropRotated(const cv::Mat& imageRef,
                        const std::vector<cv::Point2f>& pointsRef);
    std::string RecognizeCrop(const cv::Mat& cropRef, float& confidenceRef);
    std::string DecodeGreedy(const cv::Mat& probsRef, int stepCount,
                             int classCount) const;
    std::string DecodeConstrained(const cv::Mat& probsRef, int stepCount,
                                  int classCount) const;
    std::string CharactersToText(const std::vector<int>& indicesRef) const;
    void LoadLexicon(const std::string& dictPathRef);

    cv::dnn::Net m_detNet;
    cv::dnn::Net m_recNet;
    std::vector<std::string> m_characters;
    std::vector<std::string> m_lexicon;
    bool m_isLoaded = false;
};