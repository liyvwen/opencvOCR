/**
 * @file climode.cpp
 * @brief 命令行批量识别实现。
 */
#include "climode.h"

#include "imageio.h"
#include "modelpaths.h"
#include "ocrengine.h"

#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>
#include <QTextStream>

#include <string>

namespace {

const char* const IMAGE_FILTERS = "*.jpg *.jpeg *.png *.bmp";

QString DefaultInputDir()
{
    const QString desktop = QStandardPaths::writableLocation(QStandardPaths::DesktopLocation);
    const QString testDir = QDir(desktop).absoluteFilePath("test");
    return QDir(testDir).exists() ? testDir : desktop;
}

}  // namespace

int RunCli(const QStringList& argumentsRef)
{
    QTextStream out(stdout);
    QString inputDirPath;
    QString outputDirPath;
    QString detPath;
    QString recPath;
    QString dictPath;

    for (int index = 2; index < argumentsRef.size(); ++index) {
        const QString& argumentRef = argumentsRef.at(index);
        const bool hasValue = index + 1 < argumentsRef.size();
        if (argumentRef == QLatin1String("--input") && hasValue) {
            inputDirPath = argumentsRef.at(++index);
        } else if (argumentRef == QLatin1String("--output") && hasValue) {
            outputDirPath = argumentsRef.at(++index);
        } else if (argumentRef == QLatin1String("--det") && hasValue) {
            detPath = argumentsRef.at(++index);
        } else if (argumentRef == QLatin1String("--rec") && hasValue) {
            recPath = argumentsRef.at(++index);
        } else if (argumentRef == QLatin1String("--dict") && hasValue) {
            dictPath = argumentsRef.at(++index);
        }
    }

    if (inputDirPath.isEmpty()) {
        inputDirPath = DefaultInputDir();
    }
    if (outputDirPath.isEmpty()) {
        outputDirPath = QDir(inputDirPath).absoluteFilePath("ocr_output");
    }
    QString defaultDetPath;
    QString defaultRecPath;
    QString defaultDictPath;
    modelpaths::ResolveDefaultModels(defaultDetPath, defaultRecPath, defaultDictPath);
    if (detPath.isEmpty()) {
        detPath = defaultDetPath;
    }
    if (recPath.isEmpty()) {
        recPath = defaultRecPath;
    }
    if (dictPath.isEmpty()) {
        dictPath = defaultDictPath;
    }

    const QDir inputDir(inputDirPath);
    if (!inputDir.exists()) {
        out << "Input directory not found: " << inputDirPath << "\n";
        return 1;
    }
    if (detPath.isEmpty() || recPath.isEmpty() || dictPath.isEmpty()) {
        out << "Model files not found. Set --det/--rec/--dict or OCR_MODELS_DIR.\n";
        return 1;
    }

    OcrEngine engine;
    std::string error;
    if (!engine.Load(detPath.toStdString(), recPath.toStdString(),
                     dictPath.toStdString(), &error)) {
        out << "Failed to load models: " << QString::fromStdString(error) << "\n";
        return 1;
    }
    if (!QDir().mkpath(outputDirPath)) {
        out << "Cannot create output directory: " << outputDirPath << "\n";
        return 1;
    }
    if (engine.LexiconSize() > 0) {
        out << "Lexicon constrained decoding: " << engine.LexiconSize()
            << " words\n";
    }
    out << "Det: " << detPath << "\nRec: " << recPath << "\nDict: " << dictPath
        << "\n";

    const QFileInfoList files = inputDir.entryInfoList(
        QString(IMAGE_FILTERS).split(QLatin1Char(' ')), QDir::Files, QDir::Name);
    out << "Images: " << files.size() << ", output: " << outputDirPath << "\n";

    int failed = 0;
    for (int index = 0; index < files.size(); ++index) {
        const QString& filePathRef = files.at(index).absoluteFilePath();
        cv::Mat image;
        QString loadError;
        if (!imageio::LoadImage(filePathRef, image, &loadError)) {
            out << "[" << index + 1 << "/" << files.size() << "] "
                << files.at(index).fileName() << ": load failed\n";
            ++failed;
            continue;
        }
        const OcrResult result = engine.Run(image);
        const QString outputPath = QDir(outputDirPath).absoluteFilePath(
            files.at(index).completeBaseName() + "_ocr.jpg");
        QString saveError;
        if (!imageio::SaveImage(outputPath, result.annotated, &saveError)) {
            out << "  save failed: " << saveError << "\n";
            ++failed;
        }
        out << "[" << index + 1 << "/" << files.size() << "] "
            << files.at(index).fileName() << ": " << int(result.boxes.size())
            << " boxes\n";
        for (const OcrBox& boxRef : result.boxes) {
            out << "  " << QString::fromStdString(boxRef.text) << " ("
                << QString::number(boxRef.confidence, 'f', 2) << ")\n";
        }
        out.flush();
    }
    out << "Done. failed: " << failed << "\n";
    return failed == files.size() ? 1 : 0;
}