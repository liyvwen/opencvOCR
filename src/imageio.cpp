/**
 * @file imageio.cpp
 * @brief 图片读写工具实现。
 */
#include "imageio.h"

#include <QFile>
#include <QFileInfo>

#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>

#include <string>
#include <vector>

namespace imageio {

bool LoadImage(const QString& pathRef, cv::Mat& imageRef, QString* errorPtr)
{
    QFile file(pathRef);
    if (!file.open(QIODevice::ReadOnly)) {
        if (errorPtr != nullptr) {
            *errorPtr = "无法打开图片: " + pathRef;
        }
        return false;
    }
    const QByteArray data = file.readAll();
    if (data.isEmpty()) {
        if (errorPtr != nullptr) {
            *errorPtr = "图片为空: " + pathRef;
        }
        return false;
    }
    const std::vector<uchar> buffer(data.begin(), data.end());
    imageRef = cv::imdecode(buffer, cv::IMREAD_COLOR);
    if (imageRef.empty()) {
        if (errorPtr != nullptr) {
            *errorPtr = "无法解码图片: " + pathRef;
        }
        return false;
    }
    return true;
}

bool SaveImage(const QString& pathRef, const cv::Mat& imageRef, QString* errorPtr)
{
    if (imageRef.empty()) {
        if (errorPtr != nullptr) {
            *errorPtr = "待保存图片为空";
        }
        return false;
    }
    QString suffix = QFileInfo(pathRef).suffix().toLower();
    if (suffix.isEmpty()) {
        suffix = "jpg";
    }
    const std::string extension = "." + suffix.toStdString();
    std::vector<uchar> buffer;
    const std::vector<int> parameters = suffix == "jpg" ? std::vector<int>{cv::IMWRITE_JPEG_QUALITY, 95}
                                                       : std::vector<int>{};
    if (!cv::imencode(extension, imageRef, buffer, parameters)) {
        if (errorPtr != nullptr) {
            *errorPtr = "无法编码图片: " + pathRef;
        }
        return false;
    }
    QFile file(pathRef);
    if (!file.open(QIODevice::WriteOnly)) {
        if (errorPtr != nullptr) {
            *errorPtr = "无法写入图片: " + pathRef;
        }
        return false;
    }
    const qint64 expected = qint64(buffer.size());
    if (file.write(reinterpret_cast<const char*>(buffer.data()), expected) != expected) {
        if (errorPtr != nullptr) {
            *errorPtr = "写入图片不完整: " + pathRef;
        }
        return false;
    }
    return true;
}

QImage MatToQImage(const cv::Mat& imageRef)
{
    if (imageRef.empty()) {
        return QImage();
    }
    cv::Mat rgb;
    cv::cvtColor(imageRef, rgb, cv::COLOR_BGR2RGB);
    return QImage(rgb.data, rgb.cols, rgb.rows, int(rgb.step),
                  QImage::Format_RGB888)
        .copy();
}

}  // namespace imageio