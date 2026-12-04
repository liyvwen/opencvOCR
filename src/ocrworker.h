/**
 * @file ocrworker.h
 * @brief 后台批量 OCR 线程。
 */
#pragma once

#include <QImage>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QThread>

/**
 * @brief 一次批量识别任务的参数。
 */
struct OcrTask {
    QStringList imageFiles;   ///< 待处理图片列表。
    QString outputDir;        ///< 标注图片输出目录。
    QString detModelPath;     ///< 检测模型路径。
    QString recModelPath;     ///< 识别模型路径。
    QString dictPath;         ///< 字符表路径。
};

/**
 * @brief 在独立线程中逐张执行检测 + 识别并保存标注图。
 */
class OcrWorker : public QThread {
    Q_OBJECT
public:
    explicit OcrWorker(const OcrTask& taskRef, QObject* parentPtr = nullptr);
    ~OcrWorker() override = default;

    void run() override;

signals:
    /// 每处理完一张图片发出一次进度。
    void ProgressSignal_Worker(int completed, int total, const QString& fileName);

    /// 单张图片完成，携带标注图和文字摘要。
    void ImageDoneSignal_Worker(int index, const QImage& annotated,
                                const QString& summary);

    /// 全部完成。
    void FinishedSignal_Worker(int processed, int failed);

    /// 初始化失败等错误。
    void ErrorSignal_Worker(const QString& message);

private:
    OcrTask m_task;
};