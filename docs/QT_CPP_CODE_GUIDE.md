# Qt/C++ 代码阅读指南：以 OcrBoxer 为例

> 适合谁：学过一点 C++ 语法，但没写过 Qt 的人。
>
> 读完这份文档，你应该能回答四个问题：
> 1. 程序从哪里开始执行？
> 2. 点击“开始识别”以后，代码按什么顺序跑？
> 3. 界面为什么不会卡住？
> 4. 一张图片是怎样一步步变成带框标注图的？

---

## 1. 先看全貌

这个程序做一件事：**批量读取一个文件夹里的图片，检测文字行、识别英文字符，把框画到原图上并保存**。

它有两种运行方式：

| 方式 | 启动命令 | 入口 |
|---|---|---|
| 图形界面（GUI） | `run.bat` | `main.cpp` → `MainWindow` |
| 命令行（CLI） | `run.bat --cli --input ... --output ...` | `main.cpp` → `RunCli()` |

代码分成三层，先记住这个分工，后面就不会迷路：

```
┌─────────────────────────────────────────────┐
│ 界面层：MainWindow（窗口、按钮、进度、预览） │
│ 文件：mainwindow.h / mainwindow.cpp          │
└───────────────────┬─────────────────────────┘
                    │ 创建任务、启动线程
┌───────────────────▼─────────────────────────┐
│ 调度层：OcrWorker（后台线程里逐张处理图片）  │
│ 文件：ocrworker.h / ocrworker.cpp            │
└───────────────────┬─────────────────────────┘
                    │ 调用
┌───────────────────▼─────────────────────────┐
│ 算法层：OcrEngine（检测 + 识别 + 画框）      │
│ 文件：ocrengine.h / ocrengine.cpp            │
└─────────────────────────────────────────────┘
```

辅助模块：

| 文件 | 作用 |
|---|---|
| `src/main.cpp` | 程序入口，决定进入 GUI 还是 CLI |
| `src/modelpaths.*` | 在若干候选目录里找模型文件 |
| `src/imageio.*` | 读写图片（支持中文路径） |
| `src/climode.*` | 命令行批量处理 |
| `CMakeLists.txt` | 告诉编译器：源文件有哪些、链接哪些库、输出到哪里 |

---

## 2. 读代码前必须知道的 Qt/C++ 知识

### 2.1 `.h` 和 `.cpp` 是一对

- `.h`（头文件）写**声明**：这个类叫什么、有哪些函数、有哪些成员变量。
- `.cpp`（源文件）写**实现**：函数具体怎么做事。

例如 [ocrengine.h](../src/ocrengine.h) 里写着：

```cpp
class OcrEngine {
public:
    bool Load(...);          // 只有声明，没有函数体
    OcrResult Run(...);
};
```

真正的代码在 [ocrengine.cpp](../src/ocrengine.cpp)：

```cpp
bool OcrEngine::Load(...)    // OcrEngine:: 表示“这是 OcrEngine 类的函数”
{
    ...
}
```

头文件开头的 `#pragma once` 是“只允许被包含一次”，防止重复定义。

### 2.2 类、构造函数、成员变量

`MainWindow` 是一个类，继承自 Qt 的 `QMainWindow`（一个现成的窗口类）。

```cpp
class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget* parentPtr = nullptr);  // 构造函数
    ~MainWindow() override;                             // 析构函数
};
```

- **构造函数**：创建对象时自动执行。`MainWindow::MainWindow()` 里会建界面、扫描图片。
- **析构函数**：对象销毁时执行。这里用默认实现即可。
- `explicit`：防止意外的隐式类型转换，初学可以先忽略。
- `override`：表示“我重写了父类的虚函数”，写错名字时编译器会报错。

成员变量命名有固定习惯：

| 写法 | 含义 |
|---|---|
| `m_imageFiles` | `m_` 表示类的成员变量（member） |
| `m_previewLabelPtr` | 末尾 `Ptr` 表示这是指针 |
| `taskRef` / `imageRef` | 末尾 `Ref` 表示这是引用参数 |
| `MAX_SIZE` | 全大写表示常量 |

这些不是 Qt 强制要求，而是本项目的统一风格，方便一眼看出变量身份。

### 2.3 本项目常见的几种数据类型

| 类型 | 来自 | 说明 |
|---|---|---|
| `QString` | Qt | Unicode 字符串，能正确处理中文路径 |
| `QStringList` | Qt | 字符串列表，相当于 `QList<QString>` |
| `QVector<T>` | Qt | 动态数组，类似 `std::vector` |
| `QImage` | Qt | Qt 的图片类型，用于界面显示 |
| `cv::Mat` | OpenCV | OpenCV 的图片/矩阵类型，像素格式是 BGR |
| `std::string` | C++ 标准库 | 识别结果是 UTF-8 字节串 |
| `std::vector<T>` | C++ 标准库 | 动态数组 |

转换关系：

```
文件 → QFile 读成字节 → cv::imdecode → cv::Mat（BGR）
cv::Mat → cv::cvtColor(BGR→RGB) → QImage → 显示到 QLabel
```

### 2.4 信号与槽（Qt 最核心的机制）

先记住一句话：**信号是“事情发生了”的广播，槽是“收到广播后要做的事”**。

例如按钮被点击：

```cpp
// mainwindow.cpp:136
connect(m_startButtonPtr, &QPushButton::clicked,
        this, &MainWindow::Click_startButton);
```

`connect` 的四个参数：

| 参数 | 例子 | 含义 |
|---|---|---|
| 发送者 | `m_startButtonPtr` | 谁发出信号 |
| 信号 | `&QPushButton::clicked` | 发什么信号 |
| 接收者 | `this` | 谁来处理 |
| 槽函数 | `&MainWindow::Click_startButton` | 调用哪个函数 |

槽函数在类里这样声明（[mainwindow.h](../src/mainwindow.h#L37)）：

```cpp
private slots:
    void Click_startButton();
```

`emit` 用来发出信号：

```cpp
emit ProgressSignal_Worker(completed, total, fileName);
```

`emit` 本身是一个空宏，真正的派发由 Qt 完成。

**跨线程的信号槽**：当发送者在工作线程、接收者在界面线程时，Qt 会自动使用“队列连接”（Queued Connection）：把信号参数复制一份排队，等界面线程空闲时再调用槽。这样界面控件永远只在界面线程被修改，不会出现两个线程同时改界面的崩溃。

### 2.5 `Q_OBJECT` 和 moc

类里写了 `Q_OBJECT` 才支持信号槽。Qt 的构建工具 **moc** 会扫描这些头文件，自动生成额外的 C++ 代码。`CMakeLists.txt` 里的 `set(CMAKE_AUTOMOC ON)` 就是让 CMake 自动做这件事。

如果漏写 `Q_OBJECT`，`connect` 会编译失败或运行时报“找不到信号”。

### 2.6 事件循环：`app.exec()` 为什么不会返回

[main.cpp:35](../src/main.cpp#L35)：

```cpp
return application.exec();
```

`exec()` 会进入一个**事件循环**，大致是：

```
while (程序没退出) {
    取出一个事件（鼠标点击、键盘、窗口重绘、信号……）
    找到对应的处理函数并调用
}
```

所以 `main()` 并没有“卡死”，而是在不停地处理事件。按钮点击、进度更新、窗口缩放，都是通过这个循环触发的。

也正因为界面线程只有这一个循环，**任何耗时操作都不能直接写在槽函数里**，否则事件循环被占住，窗口就无法重绘、无法响应，看起来像“卡死”。这就是要用后台线程的原因。

### 2.7 `QThread`：后台线程

`OcrWorker` 继承自 `QThread`，并重写 `run()`：

```cpp
class OcrWorker : public QThread {
    Q_OBJECT
    void run() override;
};
```

调用 `m_workerPtr->start()` 后，Qt 会创建一条新线程，并在新线程里执行 `run()`。`run()` 里的循环再怎么慢，也不会挡住界面线程。

主线程通过信号得知进度：

```
工作线程                         界面线程
   │                                │
   │ emit ProgressSignal_Worker ───▶│ 进度条更新
   │ emit ImageDoneSignal_Worker ──▶│ 预览图和日志更新
   │ emit FinishedSignal_Worker ───▶│ 恢复按钮
```

注意：`OcrWorker` 对象本身是在界面线程创建的，所以它的“对象归属线程”是界面线程；只有 `run()` 函数体在新线程执行。这是 Qt 里常见的写法。

### 2.8 CMake 做了什么

[CMakeLists.txt](../CMakeLists.txt) 主要做四件事：

1. 收集 `src/*.cpp` 和 `src/*.h`（`file(GLOB_RECURSE ...)`），新增文件不用改 CMake。
2. 找 Qt 5 和 OpenCV（`find_package`）。
3. 把源文件编译成 `OcrBoxer.exe`，链接 `Qt5::Widgets`、`Qt5::Gui`、`Qt5::Core`、OpenCV 库。
4. 输出到 `bin/` 目录，并打开 AUTOMOC 处理信号槽。

---

## 3. 启动阶段：从双击 exe 到窗口出现

### 3.1 `main()`：先判断模式

[main.cpp:16-35](../src/main.cpp#L16-L35)：

```cpp
int main(int argc, char* argv[])
{
    const bool isCli = argc > 1 && QString::fromLocal8Bit(argv[1]) == "--cli";
    if (isCli) {
        QCoreApplication application(argc, argv);
        return RunCli(application.arguments());
    }
    // GUI 模式：隐藏控制台黑窗
    ...
    QApplication application(argc, argv);
    MainWindow window;
    window.show();
    return application.exec();
}
```

按顺序理解：

1. 看第一个参数是不是 `--cli`。
2. 是 → 创建 `QCoreApplication`（不需要界面），调用 `RunCli()`，结束。
3. 否 → 隐藏控制台窗口，创建 `QApplication`（GUI 必需，负责窗口、字体、事件循环）。
4. 在栈上创建 `MainWindow window;`，构造函数立即执行。
5. `window.show()` 让窗口显示。
6. `application.exec()` 进入事件循环，直到窗口关闭。

### 3.2 `MainWindow` 构造函数

[mainwindow.cpp:50-59](../src/mainwindow.cpp#L50-L59)：

```cpp
MainWindow::MainWindow(QWidget* parentPtr)
    : QMainWindow(parentPtr)
{
    BuildUi();                       // 第一步：搭界面
    const QString inputDir = DefaultInputDir();   // 默认桌面\test
    m_inputPathEditPtr->setText(...);
    m_outputPathEditPtr->setText(...);
    LoadImages();                    // 第二步：扫描图片
}
```

构造函数只做三件事：**搭界面、填默认路径、扫描图片**。

### 3.3 `BuildUi()`：界面是怎么搭出来的

[mainwindow.cpp:63-145](../src/mainwindow.cpp#L63-L145) 全部是“创建控件 → 放进布局 → 连接信号”。

控件与成员变量的对应关系：

| 控件 | 成员变量 | 作用 |
|---|---|---|
| 输入路径输入框 | `m_inputPathEditPtr` | 显示/编辑图片文件夹 |
| 输出路径输入框 | `m_outputPathEditPtr` | 显示/编辑输出目录 |
| “浏览...”按钮 | `m_browseButtonPtr` | 选择输入文件夹 |
| “开始识别”按钮 | `m_startButtonPtr` | 启动批量识别 |
| 文件列表 | `m_fileListPtr` | 显示待处理图片 |
| 预览标签 | `m_previewLabelPtr` | 显示原图或标注图 |
| 日志框 | `m_logEditPtr` | 显示每张图的识别结果 |
| 进度条 | `m_progressBarPtr` | 显示处理进度 |

布局用 `QVBoxLayout`（竖向）、`QHBoxLayout`（横向）和 `QSplitter`（可拖动分隔条）组合而成。界面代码不需要逐行背，知道“哪个控件对应哪个变量”即可。

最后是信号槽连接表（[mainwindow.cpp:136-144](../src/mainwindow.cpp#L136-L144)）：

| 用户动作 | 发出的信号 | 调用的槽 |
|---|---|---|
| 点击“浏览...” | `clicked` | `Click_browseButton()` |
| 点击“打开输出目录” | `clicked` | `Click_openOutputButton()` |
| 点击“开始识别” | `clicked` | `Click_startButton()` |
| 在列表里换选中项 | `currentRowChanged` | `CurrentChangedSlot_fileList()` |
| 输入框编辑完成 | `editingFinished` | `LoadImages()` |

### 3.4 `LoadImages()`：扫描文件夹

[mainwindow.cpp:333-363](../src/mainwindow.cpp#L333-L363)：

1. 取输入框里的路径。
2. 用 `QDir::entryInfoList` 找出 `*.jpg *.jpeg *.png *.bmp`。
3. 把完整路径存进 `m_imageFiles`，把文件名加进左侧列表。
4. 选中第 0 行；这会触发 `CurrentChangedSlot_fileList(0)`。
5. 槽函数调用 `ShowIndex(0)`；还没有识别结果时，调用 `ShowOriginalImage()`。
6. `ShowOriginalImage()` 用 `imageio::LoadImage()` 读图，转成 `QImage`，再按预览区大小缩放显示。

`imageio::LoadImage()` 没有直接用 `cv::imread(path)`，而是：

```
QFile 按字节读取 → std::vector<uchar> → cv::imdecode
```

原因是 Windows 下 `cv::imread` 对中文路径支持不好，而 `QFile` 可以正确处理 Unicode 路径。

---

## 4. 核心流程：点击“开始识别”之后发生了什么

这是整份文档最重要的一节。建议对照代码，按下面的顺序走一遍。

### 4.1 第一步：检查参数（界面线程）

`Click_startButton()`，[mainwindow.cpp:199-270](../src/mainwindow.cpp#L199-L270)：

1. 如果已经在运行（`m_isRunning`），直接返回，防止重复点击。
2. 检查输入文件夹是否存在。
3. 检查 `m_imageFiles` 是否为空。
4. 确定输出目录；为空就用 `<输入目录>/ocr_output`。
5. 调用 `QDir().mkpath()` 创建输出目录。
6. 调用 `ResolveModelPaths()` 找三个模型文件。
7. 清空上次的预览缓存、日志、进度，重置界面状态。
8. 组装 `OcrTask`（图片列表、输出目录、三个模型路径）。
9. 创建 `OcrWorker`，连接信号，启动线程。

### 4.2 第二步：找模型文件

`ResolveModelPaths()` 直接转调 [modelpaths.cpp:52-68](../src/modelpaths.cpp#L52-L68) 的 `ResolveDefaultModels()`。

它按以下候选目录依次查找（[modelpaths.cpp:14-27](../src/modelpaths.cpp#L14-L27)）：

1. 环境变量 `OCR_MODELS_DIR`
2. `exe 所在目录/models`
3. `exe 所在目录/../models`
4. 当前工作目录/models
5. 当前工作目录/../models

然后优先找 v5 三件套：

```
PP-OCRv5_mobile_det.onnx
PP-OCRv5_mobile_rec_static320.onnx
ppocrv5_dict.txt
```

三个都存在就用 v5；否则退回 v4：

```
PP-OCRv4_mobile_det.onnx
en_PP-OCRv4_mobile_rec_static320.onnx
en_dict.txt
```

### 4.3 第三步：启动后台线程

```cpp
m_workerPtr = new OcrWorker(task, this);
connect(...);       // 连接进度、单张完成、全部完成、错误等信号
m_workerPtr->start();
```

`start()` 之后，`OcrWorker::run()` 在**新线程**里开始执行。界面线程立刻回到事件循环，继续响应鼠标和重绘，所以窗口不会卡。

### 4.4 第四步：工作线程逐张处理

`OcrWorker::run()`，[ocrworker.cpp:20-67](../src/ocrworker.cpp#L20-L67)：

```cpp
OcrEngine engine;                       // 只加载一次模型
engine.Load(det, rec, dict, &error);

for (每张图片) {
    if (isInterruptionRequested()) break;      // 用户关闭窗口时退出
    imageio::LoadImage(file, image);           // 读图
    OcrResult result = engine.Run(image);      // 检测 + 识别
    imageio::SaveImage(outputPath, result.annotated);  // 保存 xxx_ocr.jpg
    emit ImageDoneSignal_Worker(...);          // 通知界面：这张完成了
    emit ProgressSignal_Worker(...);           // 通知界面：进度更新
}
emit FinishedSignal_Worker(processed, failed);
```

几个细节：

- 模型只加载一次，循环里复用，避免每张图都重新读 20MB 的 ONNX。
- 输出文件名是 `原文件名（去掉扩展名） + _ocr.jpg`。
- `isInterruptionRequested()` 配合主线程的 `requestInterruption()`，用于关闭窗口时尽快停止。
- 工作线程**不碰任何界面控件**，只发信号；所有界面更新都回到主线程的槽里做。

### 4.5 第五步：界面线程处理返回信号

信号与槽的对应关系（[mainwindow.cpp:259-268](../src/mainwindow.cpp#L259-L268)）：

| 工作线程信号 | 界面线程槽 | 做什么 |
|---|---|---|
| `ProgressSignal_Worker` | `ProgressSlot_Worker` | 更新进度条和状态栏 |
| `ImageDoneSignal_Worker` | `ImageDoneSlot_Worker` | 存下标注图/摘要，追加日志，若当前选中就刷新预览 |
| `FinishedSignal_Worker` | `FinishedSlot_Worker` | 状态栏显示成功/失败数量 |
| `ErrorSignal_Worker` | `ErrorSlot_Worker` | 弹窗显示错误 |
| `QThread::finished` | `FinishedSlot_Thread` | 把 `m_workerPtr` 置空，恢复按钮可用 |
| `QThread::finished` | `deleteLater` | 让 Qt 安全地销毁线程对象 |

### 4.6 完整时序图

```
用户点击“开始识别”
        │
        ▼
Click_startButton()                         [界面线程]
  ├─ 检查目录 / 图片 / 输出目录
  ├─ ResolveModelPaths() → 找到模型
  ├─ 填 OcrTask
  └─ new OcrWorker(...); start()
        │
        ▼
OcrWorker::run()                            [工作线程]
  ├─ OcrEngine::Load()                      加载两个 ONNX + 字典 + 词典
  └─ for 每张图片:
       ├─ imageio::LoadImage()              读图（支持中文路径）
       ├─ OcrEngine::Run()                  检测 + 识别 + 画框
       │    ├─ 小图增强/放大
       │    ├─ DetectBoxes()                检测文字框
       │    ├─ SortBoxes() / BuildTargets() 排序、同行合并
       │    ├─ 尺寸过滤
       │    ├─ CropRotated()                裁剪文字行
       │    ├─ RecognizeCrop()              识别文字
       │    │    └─ 贪心解码 / 词典约束解码
       │    └─ DrawResult()                 画框和文字
       ├─ imageio::SaveImage()              保存 xxx_ocr.jpg
       └─ emit 进度/完成信号 ───────────────┐
                                             │
        ┌────────────────────────────────────┘
        ▼
ProgressSlot_Worker / ImageDoneSlot_Worker  [界面线程]
  ├─ 更新进度条
  ├─ 追加日志
  └─ 刷新预览图
        │
        ▼
FinishedSignal_Worker → 状态栏“完成”
QThread::finished → 恢复按钮、释放 worker
```

---

## 5. 算法层：`OcrEngine::Run()` 逐段解释

文件：[ocrengine.cpp](../src/ocrengine.cpp)。入口在 [533 行](../src/ocrengine.cpp#L533)。

### 5.1 `Load()`：加载模型和字典

[ocrengine.cpp:483-526](../src/ocrengine.cpp#L483-L526)：

1. `cv::dnn::readNetFromONNX()` 读检测模型和识别模型。
2. 用 `std::ifstream` 逐行读字符表。
3. 在字符表最前面插入一个空字符串，作为 CTC 的 **blank（索引 0）**。
4. 在字符表最后追加一个空格，对应 PaddleOCR 的 `use_space_char`。
5. 读取与字典同目录的 `lexicon.txt`（如果存在），启用词典约束。

加载完成后：

```
m_characters[0] = ""        ← CTC blank
m_characters[1..N] = 字典里的字符
m_characters[N+1] = " "     ← 追加的空格
```

所以类别数 = 1 + 字典行数 + 1。v5 字典 18383 行 → 18385 类；v4 英文 95 行 → 97 类。

### 5.2 `Run()`：一张图的主流程

[ocrengine.cpp:533-598](../src/ocrengine.cpp#L533-L598)：

#### 第 1 步：准备工作图

```cpp
if (长边 < 960) {
    做 CLAHE 对比度增强;
    双三次放大到长边 960;
}
```

小图（例如 160×50 的试纸特写）如果不放大，检测模型会把它缩小，文字只剩几个像素，直接漏检。

同时计算：

```cpp
scaleX = 工作图宽 / 原图宽;
scaleY = 工作图高 / 原图高;
```

后面把框坐标除回去，就能画在原图上。

#### 第 2 步：检测文字框

`DetectBoxes()`，[ocrengine.cpp:601-674](../src/ocrengine.cpp#L601-L674)：

1. 长边缩放到不超过 960，宽高补齐到 32 的倍数。
2. 归一化：除以 255，再按 ImageNet 均值/方差标准化。
3. `blobFromImage` → `setInput` → `forward()`。
4. 输出是一张概率图 `[1, 1, H, W]`，每个像素表示“这里是文字”的概率。
5. 用 0.3 阈值二值化，找轮廓 `findContours`。
6. 每个轮廓取最小外接矩形 `minAreaRect`。
7. 计算框内平均概率，低于 0.6 的丢弃。
8. 用 `unclip_ratio=1.5` 把框向外扩一点，避免文字边缘被切掉。
9. 坐标映射回工作图。

#### 第 3 步：排序和同行合并

- `SortBoxes()`（[178 行](../src/ocrengine.cpp#L178)）：从上到下、从左到右排序，保证结果顺序稳定。
- `BuildTargets()`（[275 行](../src/ocrengine.cpp#L275)）：同一行、垂直方向重叠、水平间距不超过 0.8 倍行高的框合并成一个目标。

合并的意义：`OPI OPI` 可能被检测成两个甚至更多碎框，合并后再识别，结果更完整。

#### 第 4 步：输出框过滤

[ocrengine.cpp:540-545](../src/ocrengine.cpp#L540-L545) 调用 `IsBoxAccepted()`，按**原图像素**判断：

```cpp
height > MIN_BOX_HEIGHT           // 当前为 20px
width  > MIN_BOX_ASPECT_RATIO * height   // 当前宽必须大于 2 倍高
```

不满足的框直接跳过，既减少误检，也省掉无用的识别计算。常量在 [ocrengine.cpp:36-38](../src/ocrengine.cpp#L36-L38)。

#### 第 5 步：裁剪

- 合并框：直接按矩形裁剪。
- 单个斜框：`CropRotated()` 用四点透视变换，把文字行“摆正”再裁出来。

#### 第 6 步：识别

`RecognizeCrop()`，[ocrengine.cpp:703-747](../src/ocrengine.cpp#L703-L747)：

1. 高度缩放到 48。
2. 宽度按比例缩放，最大 320。
3. 画布是 `320×48`，右边不够的部分补 0。
4. 像素归一化：`x / 127.5 - 1`，范围变成 `[-1, 1]`。
5. `blobFromImage`（得到 `[1, 3, 48, 320]`）→ `forward()`。
6. 输出 `[1, 40, 类别数]`：40 个时间步，每一步是各类别的概率。

#### 第 7 步：解码

两种模式：

- **无词典**：`DecodeGreedy()` 每个时间步取概率最大的类别，去掉 blank 和连续重复字符（CTC 贪心解码）。
- **有词典**：`DecodeConstrained()` 做词典约束的 CTC 前缀束搜索，结果只能由词表里的词组成；失败时退回贪心。

置信度 = 每个时间步最大概率的平均值。低于 0.5、结果为空、或只剩一个可见字符的结果会被丢弃（[ocrengine.cpp:579-584](../src/ocrengine.cpp#L579-L584)）。

#### 第 8 步：坐标还原和画图

- 四个点分别除以 `scaleX/scaleY`，得到原图坐标。
- `DrawResult()`（[897 行](../src/ocrengine.cpp#L897)）画红色四边形和绿色文字标签。
- 返回 `OcrResult { boxes, annotated }`。

---

## 6. CLI 模式

`RunCli()` 在 [climode.cpp:31-137](../src/climode.cpp#L31-L137)。

流程比 GUI 简单得多：

1. 解析 `--input`、`--output`、`--det`、`--rec`、`--dict`。
2. 没给的参数用默认值（输入默认桌面 `test`，输出默认 `ocr_output`）。
3. 调用同一个 `ResolveDefaultModels()` 找模型。
4. `OcrEngine::Load()`。
5. 遍历文件夹，`engine.Run()`，保存图片，打印每张图的框和文字。
6. 返回失败张数。

GUI 和 CLI 用的是**同一个** `OcrEngine`，所以算法行为完全一致。调试算法时用 CLI 更方便，因为可以直接看终端输出。

---

## 7. 建议的阅读顺序

不要从 941 行的 `ocrengine.cpp` 硬啃。按这个顺序读：

1. `CMakeLists.txt`：知道工程怎么组成。
2. `src/main.cpp`：知道入口和两种模式。
3. `src/mainwindow.h`：先看类里有哪些函数和成员（声明比实现好读）。
4. `src/mainwindow.cpp`：重点看构造函数、`BuildUi()`、`Click_startButton()`。
5. `src/ocrworker.h` / `.cpp`：理解线程和信号。
6. `src/ocrengine.h`：看对外接口 `Load()` / `Run()`。
7. `src/ocrengine.cpp`：先读 `Run()`（533 行），再按调用顺序看 `DetectBoxes()`、`BuildTargets()`、`RecognizeCrop()`。
8. `src/modelpaths.*`、`src/imageio.*`：辅助模块，最后看。
9. `src/climode.cpp`：对照 GUI 流程看 CLI 流程。

---

## 8. 动手调试

### 8.1 打断点

在 Qt Creator 里打开工程，选择 **Desktop Qt 5.15.2 MinGW 64-bit** 套件，在以下位置打断点最有用：

| 位置 | 看什么 |
|---|---|
| [mainwindow.cpp:199](../src/mainwindow.cpp#L199) `Click_startButton` | 输入路径、图片数量、模型路径 |
| [ocrworker.cpp:20](../src/ocrworker.cpp#L20) `run` | 线程是否启动、`Load` 是否成功 |
| [ocrengine.cpp:533](../src/ocrengine.cpp#L533) `Run` | 每张图的尺寸、缩放比例 |
| [ocrengine.cpp:601](../src/ocrengine.cpp#L601) `DetectBoxes` | 检测出多少个轮廓/框 |
| [ocrengine.cpp:703](../src/ocrengine.cpp#L703) `RecognizeCrop` | 裁剪图大小、识别输出 shape |
| [ocrengine.cpp:578](../src/ocrengine.cpp#L578) | 哪些结果被过滤掉 |

### 8.2 用 CLI 观察输出

```bat
run.bat --cli --input C:\Users\Administrator\Desktop\test --output D:\out
```

终端会打印每张图的框数量、文字和置信度，以及实际使用的模型路径。比在 GUI 里猜快得多。

### 8.3 改参数做实验

`ocrengine.cpp` 顶部的匿名命名空间集中放了可调参数：

```cpp
constexpr float MIN_BOX_HEIGHT = 20.0f;       // 输出框最小高度
constexpr float MIN_BOX_ASPECT_RATIO = 2.0f;  // 输出框最小宽高比
constexpr float REC_MIN_SCORE = 0.5f;         // 最低置信度
constexpr bool ASCII_ALNUM_ONLY = true;       // 只输出 ASCII
```

改完重新构建即可。建议一次只改一个参数，用同一批图片对比输出。

### 8.4 常见“看起来像 bug”的现象

| 现象 | 原因 |
|---|---|
| GUI 双击后有个黑窗口一闪而过 | 程序是控制台子系统，`main.cpp` 在 GUI 模式下主动隐藏了它 |
| 双击 exe 启动报 `0xC0000139` | 用了不匹配的 MinGW 版本编译，需用 Qt 自带的 MinGW 8.1 重新构建 |
| 找不到模型 | 检查 `models/` 是否在 exe 同目录或上级目录，或设置 `OCR_MODELS_DIR` |
| GUI 日志里没有终端输出 | 控制台被隐藏了；调试请用 `--cli` 模式 |
| 修改代码后界面没变化 | 确认构建的是当前 `build` 目录，且 `bin/OcrBoxer.exe` 时间戳已更新 |

---

## 9. 术语表

| 术语 | 解释 |
|---|---|
| GUI | 图形用户界面，也就是窗口程序 |
| CLI | 命令行界面，在终端里运行 |
| 信号 / 槽 | Qt 的事件通知机制：发信号、收信号后执行槽函数 |
| 事件循环 | 不断取出并处理界面事件的循环，`app.exec()` 就是它 |
| 工作线程 | 后台执行耗时任务的线程，避免界面卡死 |
| 模型推理 | 把图片输入神经网络，得到输出结果 |
| blob | OpenCV DNN 使用的四维输入张量，通常是 `[N, C, H, W]` |
| CTC | 一种不需要逐字对齐的序列解码方法，OCR 识别常用 |
| blank | CTC 里的“空类别”，表示当前时间步没有字符 |
| 置信度 | 模型对识别结果的平均把握，0~1，越大越可信 |
| logits / 概率 | 模型输出的每个类别的分数/概率 |
| ONNX | 一种跨框架的神经网络模型格式，OpenCV 可以直接加载 |