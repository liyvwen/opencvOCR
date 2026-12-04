/**
 * @file mainwindow.cpp
 * @brief 批量 OCR 主窗口实现。
 */
#include "mainwindow.h"

#include "imageio.h"
#include "modelpaths.h"
#include "ocrworker.h"

#include <QCloseEvent>
#include <QDesktopServices>
#include <QDir>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPixmap>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QShowEvent>
#include <QSizePolicy>
#include <QSplitter>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

namespace {

const char* const IMAGE_FILTERS = "*.jpg *.jpeg *.png *.bmp";

QString DefaultInputDir()
{
    const QString desktop = QStandardPaths::writableLocation(QStandardPaths::DesktopLocation);
    const QString testDir = QDir(desktop).absoluteFilePath("test");
    return QDir(testDir).exists() ? testDir : desktop;
}

}  // namespace

MainWindow::MainWindow(QWidget* parentPtr)
    : QMainWindow(parentPtr)
{
    BuildUi();
    const QString inputDir = DefaultInputDir();
    m_inputPathEditPtr->setText(QDir::toNativeSeparators(inputDir));
    m_outputPathEditPtr->setText(
        QDir::toNativeSeparators(QDir(inputDir).absoluteFilePath("ocr_output")));
    LoadImages();
}

MainWindow::~MainWindow() = default;

void MainWindow::BuildUi()
{
    setWindowTitle(QStringLiteral("OCR 文字检测识别"));
    resize(1280, 820);

    auto* centralPtr = new QWidget(this);
    auto* mainLayoutPtr = new QVBoxLayout(centralPtr);
    mainLayoutPtr->setContentsMargins(8, 8, 8, 8);
    mainLayoutPtr->setSpacing(6);

    auto* inputRowPtr = new QHBoxLayout;
    inputRowPtr->addWidget(new QLabel(QStringLiteral("图片文件夹:"), centralPtr));
    m_inputPathEditPtr = new QLineEdit(centralPtr);
    m_browseButtonPtr = new QPushButton(QStringLiteral("浏览..."), centralPtr);
    inputRowPtr->addWidget(m_inputPathEditPtr, 1);
    inputRowPtr->addWidget(m_browseButtonPtr);

    auto* outputRowPtr = new QHBoxLayout;
    outputRowPtr->addWidget(new QLabel(QStringLiteral("输出目录:"), centralPtr));
    m_outputPathEditPtr = new QLineEdit(centralPtr);
    m_browseOutputButtonPtr = new QPushButton(QStringLiteral("浏览..."), centralPtr);
    outputRowPtr->addWidget(m_outputPathEditPtr, 1);
    outputRowPtr->addWidget(m_browseOutputButtonPtr);

    auto* actionRowPtr = new QHBoxLayout;
    m_startButtonPtr = new QPushButton(QStringLiteral("开始识别"), centralPtr);
    m_openOutputButtonPtr = new QPushButton(QStringLiteral("打开输出目录"), centralPtr);
    m_progressBarPtr = new QProgressBar(centralPtr);
    m_progressBarPtr->setRange(0, 1);
    m_progressBarPtr->setValue(0);
    actionRowPtr->addWidget(m_startButtonPtr);
    actionRowPtr->addWidget(m_openOutputButtonPtr);
    actionRowPtr->addWidget(m_progressBarPtr, 1);

    m_fileListPtr = new QListWidget(centralPtr);
    m_fileListPtr->setMinimumWidth(220);

    m_previewLabelPtr = new QLabel(centralPtr);
    m_previewLabelPtr->setAlignment(Qt::AlignCenter);
    m_previewLabelPtr->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    m_previewLabelPtr->setMinimumSize(1, 1);
    m_previewLabelPtr->setText(QStringLiteral("请选择图片"));
    m_previewScrollPtr = new QScrollArea(centralPtr);
    m_previewScrollPtr->setWidget(m_previewLabelPtr);
    m_previewScrollPtr->setWidgetResizable(true);
    m_previewScrollPtr->viewport()->installEventFilter(this);

    m_logEditPtr = new QPlainTextEdit(centralPtr);
    m_logEditPtr->setReadOnly(true);
    m_logEditPtr->setPlaceholderText(QStringLiteral("识别结果"));

    auto* rightSplitterPtr = new QSplitter(Qt::Vertical, centralPtr);
    rightSplitterPtr->addWidget(m_previewScrollPtr);
    rightSplitterPtr->addWidget(m_logEditPtr);
    rightSplitterPtr->setStretchFactor(0, 3);
    rightSplitterPtr->setStretchFactor(1, 1);
    rightSplitterPtr->setSizes({620, 200});

    auto* splitterPtr = new QSplitter(Qt::Horizontal, centralPtr);
    splitterPtr->addWidget(m_fileListPtr);
    splitterPtr->addWidget(rightSplitterPtr);
    splitterPtr->setStretchFactor(0, 1);
    splitterPtr->setStretchFactor(1, 4);
    splitterPtr->setSizes({260, 1000});

    mainLayoutPtr->addLayout(inputRowPtr);
    mainLayoutPtr->addLayout(outputRowPtr);
    mainLayoutPtr->addLayout(actionRowPtr);
    mainLayoutPtr->addWidget(splitterPtr, 1);
    setCentralWidget(centralPtr);

    statusBar()->showMessage(QStringLiteral("就绪"));

    connect(m_browseButtonPtr, &QPushButton::clicked, this, &MainWindow::Click_browseButton);
    connect(m_browseOutputButtonPtr, &QPushButton::clicked, this,
            &MainWindow::Click_browseOutputButton);
    connect(m_startButtonPtr, &QPushButton::clicked, this, &MainWindow::Click_startButton);
    connect(m_openOutputButtonPtr, &QPushButton::clicked, this,
            &MainWindow::Click_openOutputButton);
    connect(m_fileListPtr, &QListWidget::currentRowChanged, this,
            &MainWindow::CurrentChangedSlot_fileList);
    connect(m_inputPathEditPtr, &QLineEdit::editingFinished, this, &MainWindow::LoadImages);
}

void MainWindow::closeEvent(QCloseEvent* eventPtr)
{
    if (m_workerPtr != nullptr && m_workerPtr->isRunning()) {
        m_workerPtr->requestInterruption();
        m_workerPtr->wait(5000);
    }
    eventPtr->accept();
}

bool MainWindow::eventFilter(QObject* watchedPtr, QEvent* eventPtr)
{
    if (watchedPtr == m_previewScrollPtr->viewport() && eventPtr->type() == QEvent::Resize) {
        RescalePreview();
    }
    return QMainWindow::eventFilter(watchedPtr, eventPtr);
}

void MainWindow::showEvent(QShowEvent* eventPtr)
{
    QMainWindow::showEvent(eventPtr);
    QTimer::singleShot(0, this, &MainWindow::RescalePreview);
}

void MainWindow::resizeEvent(QResizeEvent* eventPtr)
{
    QMainWindow::resizeEvent(eventPtr);
    RescalePreview();
}

void MainWindow::Click_browseButton()
{
    const QString dir = QFileDialog::getExistingDirectory(
        this, QStringLiteral("选择图片文件夹"), m_inputPathEditPtr->text());
    if (dir.isEmpty()) {
        return;
    }
    m_inputPathEditPtr->setText(QDir::toNativeSeparators(dir));
    m_outputPathEditPtr->setText(
        QDir::toNativeSeparators(QDir(dir).absoluteFilePath("ocr_output")));
    LoadImages();
}

void MainWindow::Click_browseOutputButton()
{
    const QString dir = QFileDialog::getExistingDirectory(
        this, QStringLiteral("选择输出目录"), m_outputPathEditPtr->text());
    if (dir.isEmpty()) {
        return;
    }
    m_outputPathEditPtr->setText(QDir::toNativeSeparators(dir));
}

void MainWindow::Click_startButton()
{
    if (m_isRunning) {
        return;
    }
    const QString inputDirPath = m_inputPathEditPtr->text().trimmed();
    QDir inputDir(inputDirPath);
    if (!inputDir.exists()) {
        QMessageBox::warning(this, QStringLiteral("提示"),
                             QStringLiteral("图片文件夹不存在：\n%1").arg(inputDirPath));
        return;
    }
    if (m_imageFiles.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("提示"),
                                 QStringLiteral("文件夹中没有图片。"));
        return;
    }

    QString outputDirPath = m_outputPathEditPtr->text().trimmed();
    if (outputDirPath.isEmpty()) {
        outputDirPath = inputDir.absoluteFilePath("ocr_output");
        m_outputPathEditPtr->setText(QDir::toNativeSeparators(outputDirPath));
    }
    if (!QDir().mkpath(outputDirPath)) {
        QMessageBox::warning(this, QStringLiteral("提示"),
                             QStringLiteral("无法创建输出目录：\n%1").arg(outputDirPath));
        return;
    }

    QString detPath;
    QString recPath;
    QString dictPath;
    ResolveModelPaths(detPath, recPath, dictPath);
    if (detPath.isEmpty() || recPath.isEmpty() || dictPath.isEmpty()) {
        QMessageBox::critical(
            this, QStringLiteral("缺少模型"),
            QStringLiteral("未找到模型文件，请确认 models 目录包含：\n"
                           "PP-OCRv4_mobile_det.onnx\n"
                           "en_PP-OCRv4_mobile_rec_static320.onnx\n"
                           "en_dict.txt\n"
                           "或设置环境变量 OCR_MODELS_DIR。"));
        return;
    }

    m_annotatedImages = QVector<QImage>(m_imageFiles.size());
    m_summaries = QVector<QString>(m_imageFiles.size());
    m_logEditPtr->clear();
    m_progressBarPtr->setRange(0, m_imageFiles.size());
    m_progressBarPtr->setValue(0);
    m_fileListPtr->setCurrentRow(0);
    SetRunningState(true);

    OcrTask task;
    task.imageFiles = m_imageFiles;
    task.outputDir = outputDirPath;
    task.detModelPath = detPath;
    task.recModelPath = recPath;
    task.dictPath = dictPath;

    m_workerPtr = new OcrWorker(task, this);
    connect(m_workerPtr, &OcrWorker::ProgressSignal_Worker, this,
            &MainWindow::ProgressSlot_Worker);
    connect(m_workerPtr, &OcrWorker::ImageDoneSignal_Worker, this,
            &MainWindow::ImageDoneSlot_Worker);
    connect(m_workerPtr, &OcrWorker::FinishedSignal_Worker, this,
            &MainWindow::FinishedSlot_Worker);
    connect(m_workerPtr, &OcrWorker::ErrorSignal_Worker, this,
            &MainWindow::ErrorSlot_Worker);
    connect(m_workerPtr, &QThread::finished, this, &MainWindow::FinishedSlot_Thread);
    connect(m_workerPtr, &QThread::finished, m_workerPtr, &QObject::deleteLater);
    m_workerPtr->start();
}

void MainWindow::Click_openOutputButton()
{
    const QString outputDirPath = m_outputPathEditPtr->text().trimmed();
    if (outputDirPath.isEmpty()) {
        return;
    }
    QDir().mkpath(outputDirPath);
    QDesktopServices::openUrl(QUrl::fromLocalFile(outputDirPath));
}

void MainWindow::CurrentChangedSlot_fileList(int row)
{
    if (row < 0 || row >= m_imageFiles.size()) {
        return;
    }
    ShowIndex(row);
}

void MainWindow::ProgressSlot_Worker(int completed, int total, const QString& fileName)
{
    m_progressBarPtr->setRange(0, total);
    m_progressBarPtr->setValue(completed);
    statusBar()->showMessage(
        QStringLiteral("正在处理 %1/%2：%3").arg(completed).arg(total).arg(fileName));
}

void MainWindow::ImageDoneSlot_Worker(int index, const QImage& annotated,
                                      const QString& summary)
{
    if (index < 0 || index >= m_imageFiles.size()) {
        return;
    }
    m_annotatedImages[index] = annotated;
    m_summaries[index] = summary;
    const QString fileName = QFileInfo(m_imageFiles.at(index)).fileName();
    m_logEditPtr->appendPlainText(
        QStringLiteral("=== %1 ===\n%2").arg(fileName, summary.isEmpty() ? QStringLiteral("(无文字)") : summary));
    if (m_fileListPtr->currentRow() == index) {
        ShowIndex(index);
    }
}

void MainWindow::FinishedSlot_Worker(int processed, int failed)
{
    statusBar()->showMessage(
        QStringLiteral("完成：成功 %1 张，失败 %2 张").arg(processed).arg(failed));
    m_logEditPtr->appendPlainText(
        QStringLiteral("--- 完成：成功 %1 张，失败 %2 张 ---").arg(processed).arg(failed));
}

void MainWindow::ErrorSlot_Worker(const QString& message)
{
    QMessageBox::critical(this, QStringLiteral("识别失败"), message);
}

void MainWindow::FinishedSlot_Thread()
{
    m_workerPtr = nullptr;
    SetRunningState(false);
}

void MainWindow::LoadImages()
{
    if (m_isRunning) {
        return;
    }
    const QString inputDirPath = m_inputPathEditPtr->text().trimmed();
    QDir inputDir(inputDirPath);
    m_imageFiles.clear();
    m_annotatedImages.clear();
    m_summaries.clear();
    m_currentImage = QImage();
    m_previewLabelPtr->clear();
    m_previewLabelPtr->setText(QStringLiteral("请选择图片"));
    m_fileListPtr->clear();
    if (!inputDir.exists()) {
        statusBar()->showMessage(QStringLiteral("目录不存在"));
        return;
    }
    const QFileInfoList fileInfos = inputDir.entryInfoList(
        QString(IMAGE_FILTERS).split(QLatin1Char(' ')), QDir::Files, QDir::Name);
    for (const QFileInfo& fileInfoRef : fileInfos) {
        m_imageFiles << fileInfoRef.absoluteFilePath();
        m_fileListPtr->addItem(fileInfoRef.fileName());
    }
    m_annotatedImages.resize(m_imageFiles.size());
    m_summaries.resize(m_imageFiles.size());
    statusBar()->showMessage(QStringLiteral("共 %1 张图片").arg(m_imageFiles.size()));
    if (!m_imageFiles.isEmpty()) {
        m_fileListPtr->setCurrentRow(0);
    }
}

void MainWindow::ShowIndex(int index)
{
    if (index < 0 || index >= m_imageFiles.size()) {
        return;
    }
    if (index < m_annotatedImages.size() && !m_annotatedImages.at(index).isNull()) {
        m_currentImage = m_annotatedImages.at(index);
        RescalePreview();
        if (index < m_summaries.size() && !m_summaries.at(index).isEmpty()) {
            statusBar()->showMessage(m_summaries.at(index).split(QLatin1Char('\n')).first());
        }
        return;
    }
    ShowOriginalImage();
}

void MainWindow::ShowOriginalImage()
{
    const int index = m_fileListPtr->currentRow();
    if (index < 0 || index >= m_imageFiles.size()) {
        return;
    }
    cv::Mat image;
    QString error;
    if (imageio::LoadImage(m_imageFiles.at(index), image, &error)) {
        m_currentImage = imageio::MatToQImage(image);
        RescalePreview();
    } else {
        m_currentImage = QImage();
        m_previewLabelPtr->setText(error);
    }
}

void MainWindow::RescalePreview()
{
    if (m_previewScrollPtr == nullptr || m_previewLabelPtr == nullptr ||
        m_currentImage.isNull()) {
        return;
    }
    const QSize area = m_previewScrollPtr->viewport()->size() - QSize(8, 8);
    if (area.width() <= 0 || area.height() <= 0) {
        return;
    }
    m_previewLabelPtr->setPixmap(QPixmap::fromImage(m_currentImage)
                                     .scaled(area, Qt::KeepAspectRatio,
                                             Qt::SmoothTransformation));
}

void MainWindow::SetRunningState(bool isRunning)
{
    m_isRunning = isRunning;
    m_startButtonPtr->setEnabled(!isRunning);
    m_browseButtonPtr->setEnabled(!isRunning);
    m_browseOutputButtonPtr->setEnabled(!isRunning);
    m_inputPathEditPtr->setEnabled(!isRunning);
    m_outputPathEditPtr->setEnabled(!isRunning);
}

void MainWindow::ResolveModelPaths(QString& detPathRef, QString& recPathRef,
                                   QString& dictPathRef)
{
    detPathRef = modelpaths::Resolve(QStringLiteral("PP-OCRv4_mobile_det.onnx"));
    recPathRef =
        modelpaths::Resolve(QStringLiteral("en_PP-OCRv4_mobile_rec_static320.onnx"));
    dictPathRef = modelpaths::Resolve(QStringLiteral("en_dict.txt"));
}