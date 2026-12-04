/**
 * @file imageio.h
 * @brief 支持中文路径的图片读写（QFile + OpenCV imdecode/imencode）。
 */
#pragma once

#include <QImage>
#include <QString>

#include <opencv2/core.hpp>

namespace imageio {

/**
 * @brief 读取图片（BGR）。
 * @param pathRef 图片路径，支持中文。
 * @param imageRef 输出图片。
 * @param errorPtr 失败时写入错误信息，可为空。
 * @return 成功返回 true。
 */
bool LoadImage(const QString& pathRef, cv::Mat& imageRef, QString* errorPtr = nullptr);

/**
 * @brief 保存图片（按后缀选择编码，jpg 质量 95）。
 * @param pathRef 输出路径，支持中文。
 * @param imageRef BGR 图片。
 * @param errorPtr 失败时写入错误信息，可为空。
 * @return 成功返回 true。
 */
bool SaveImage(const QString& pathRef, const cv::Mat& imageRef, QString* errorPtr = nullptr);

/**
 * @brief cv::Mat(BGR) 转 QImage，返回的数据已深拷贝。
 */
QImage MatToQImage(const cv::Mat& imageRef);

}  // namespace imageio