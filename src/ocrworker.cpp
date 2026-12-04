/**
 * @file ocrworker.cpp
 * @brief 后台批量 OCR 线程实现。
 */
#include "ocrworker.h"

#include "imageio.h"
#include "ocrengine.h"

#include <QDir>
#include <QFileInfo>

#include <string>

OcrWorker::OcrWorker(const OcrTask& taskRef, QObject* parentPtr)
    : QThread(parentPtr), m_task(taskRef)
{
}

void OcrWorker::run()
{
    OcrEngine engine;
    std::string error;
    if (!engine.Load(m_task.detModelPath.toStdString(),
                     m_task.recModelPath.toStdString(),
                     m_task.dictPath.toStdString(), &error)) {
        emit ErrorSignal_Worker(QString::fromStdString(error));
        return;
    }

    QDir().mkpath(m_task.outputDir);
    const int total = m_task.imageFiles.size();
    int processed = 0;
    int failed = 0;

    for (int index = 0; index < total; ++index) {
        if (isInterruptionRequested()) {
            break;
        }
        const QString& fileRef = m_task.imageFiles.at(index);
        cv::Mat image;
        QString loadError;
        if (!imageio::LoadImage(fileRef, image, &loadError)) {
            ++failed;
            emit ProgressSignal_Worker(index + 1, total, QFileInfo(fileRef).fileName());
            continue;
        }

        const OcrResult result = engine.Run(image);
        const QString baseName = QFileInfo(fileRef).completeBaseName();
        const QString outputPath =
            QDir(m_task.outputDir).absoluteFilePath(baseName + "_ocr.jpg");
        QString saveError;
        imageio::SaveImage(outputPath, result.annotated, &saveError);

        QStringList lines;
        for (const OcrBox& boxRef : result.boxes) {
            lines << QStringLiteral("%1 (%2)")
                         .arg(QString::fromStdString(boxRef.text))
                         .arg(boxRef.confidence, 0, 'f', 2);
        }
        const QImage preview = imageio::MatToQImage(result.annotated);
        emit ImageDoneSignal_Worker(index, preview, lines.join(QLatin1Char('\n')));
        ++processed;
        emit ProgressSignal_Worker(index + 1, total, QFileInfo(fileRef).fileName());
    }
    emit FinishedSignal_Worker(processed, failed);
}