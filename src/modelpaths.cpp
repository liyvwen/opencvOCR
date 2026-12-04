/**
 * @file modelpaths.cpp
 * @brief 模型文件路径查找实现。
 */
#include "modelpaths.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QStringList>

namespace {

QStringList CandidateDirs()
{
    QStringList dirs;
    const QByteArray environmentDir = qgetenv("OCR_MODELS_DIR");
    if (!environmentDir.isEmpty()) {
        dirs << QString::fromLocal8Bit(environmentDir);
    }
    const QString applicationDir = QCoreApplication::applicationDirPath();
    dirs << applicationDir + "/models"
         << applicationDir + "/../models"
         << QDir::currentPath() + "/models"
         << QDir::currentPath() + "/../models";
    return dirs;
}

}  // namespace

QString modelpaths::Resolve(const QString& fileNameRef)
{
    for (const QString& dirRef : CandidateDirs()) {
        const QString candidate = QDir(dirRef).absoluteFilePath(fileNameRef);
        if (QFileInfo::exists(candidate)) {
            return QFileInfo(candidate).canonicalFilePath();
        }
    }
    return {};
}

QString modelpaths::ModelsDir()
{
    for (const QString& dirRef : CandidateDirs()) {
        if (QFileInfo::exists(dirRef)) {
            return QDir(dirRef).absolutePath();
        }
    }
    return {};
}