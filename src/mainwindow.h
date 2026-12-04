/**
 * @file mainwindow.h
 * @brief 批量 OCR 主窗口。
 */
#pragma once

#include <QImage>
#include <QMainWindow>
#include <QString>
#include <QStringList>
#include <QVector>

class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QScrollArea;
class OcrWorker;

/**
 * @brief 选择文件夹、批量识别并预览/保存标注图片。
 */
class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget* parentPtr = nullptr);
    ~MainWindow() override;

protected:
    void closeEvent(QCloseEvent* eventPtr) override;
    void showEvent(QShowEvent* eventPtr) override;
    void resizeEvent(QResizeEvent* eventPtr) override;
    bool eventFilter(QObject* watchedPtr, QEvent* eventPtr) override;

private slots:
    void Click_browseButton();
    void Click_browseOutputButton();
    void Click_startButton();
    void Click_openOutputButton();
    void CurrentChangedSlot_fileList(int row);

    void ProgressSlot_Worker(int completed, int total, const QString& fileName);
    void ImageDoneSlot_Worker(int index, const QImage& annotated,
                              const QString& summary);
    void FinishedSlot_Worker(int processed, int failed);
    void ErrorSlot_Worker(const QString& message);
    void FinishedSlot_Thread();

private:
    void BuildUi();
    void LoadImages();
    void ShowIndex(int index);
    void ShowOriginalImage();
    void RescalePreview();
    void SetRunningState(bool isRunning);
    void ResolveModelPaths(QString& detPathRef, QString& recPathRef,
                           QString& dictPathRef);

    QLineEdit* m_inputPathEditPtr = nullptr;
    QLineEdit* m_outputPathEditPtr = nullptr;
    QListWidget* m_fileListPtr = nullptr;
    QScrollArea* m_previewScrollPtr = nullptr;
    QLabel* m_previewLabelPtr = nullptr;
    QPlainTextEdit* m_logEditPtr = nullptr;
    QProgressBar* m_progressBarPtr = nullptr;
    QPushButton* m_startButtonPtr = nullptr;
    QPushButton* m_browseButtonPtr = nullptr;
    QPushButton* m_browseOutputButtonPtr = nullptr;
    QPushButton* m_openOutputButtonPtr = nullptr;

    QStringList m_imageFiles;
    QVector<QImage> m_annotatedImages;
    QVector<QString> m_summaries;
    QImage m_currentImage;
    OcrWorker* m_workerPtr = nullptr;
    bool m_isRunning = false;
};