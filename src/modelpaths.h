/**
 * @file modelpaths.h
 * @brief 模型文件路径查找。
 */
#pragma once

#include <QString>

namespace modelpaths {

/**
 * @brief 在 exe 同级、上级目录及当前目录下查找模型文件。
 * @param fileNameRef 文件名，如 "PP-OCRv4_mobile_det.onnx"。
 * @return 找到则返回绝对路径，否则返回空字符串。
 */
QString Resolve(const QString& fileNameRef);

/**
 * @brief 返回实际使用的 models 目录（找不到时返回空字符串）。
 */
QString ModelsDir();

}  // namespace modelpaths