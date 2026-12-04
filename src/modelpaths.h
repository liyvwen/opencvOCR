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

/**
 * @brief 填充默认模型三元组：优先 PP-OCRv5，文件不全时退回 PP-OCRv4。
 * @param detPathRef 输出检测模型路径。
 * @param recPathRef 输出识别模型路径。
 * @param dictPathRef 输出字符表路径。
 */
void ResolveDefaultModels(QString& detPathRef, QString& recPathRef,
                          QString& dictPathRef);

}  // namespace modelpaths