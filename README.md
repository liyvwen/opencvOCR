# OcrBoxer

Qt 5.15 + C++ + OpenCV DNN 的批量图片文字检测/识别示例。读取一个文件夹里的图片，
用 PP-OCRv4 检测文字行、识别英文字符，并把文本框和识别结果画在图上输出。

## 文档

- [Qt/C++ 代码阅读指南](docs/QT_CPP_CODE_GUIDE.md)：从程序入口到识别完成的执行流程，适合 Qt 初学者。
- [PP-OCRv4/v5 模型转 ONNX 完整手册](docs/OCR_TO_ONNX_GUIDE.md)：环境准备、下载模型、转换命令、字典生成与验证。

## 环境

- Qt 5.15.2 `mingw81_64`（编译器使用 Qt 自带的 MinGW 8.1：`D:\soft\Qt\Qt5.12\Tools\mingw810_64`）
- OpenCV 4.10.0 MinGW 构建：`D:\soft\opencv\install`
- 平台：Windows x64

> OpenCV 必须用 MinGW 8.1 编译链接（该 OpenCV 是 MinGW 构建，不能混用 MSVC）。
> PATH 中不要使用 Qt 的 `mingw1310_64`，否则与 OpenCV/Qt 的 ABI 不一致。

## 目录结构

```
CMakeLists.txt             CMake 工程
src/
  main.cpp                 入口，GUI / --cli 两种模式
  mainwindow.*             主窗口（文件夹选择、列表、预览、日志）
  ocrworker.*              后台批量识别线程
  ocrengine.*              PP-OCR 检测 + 识别 + CTC 解码（OpenCV DNN）
  imageio.*                Unicode 路径图片读写、Mat→QImage
  modelpaths.*             模型路径查找
  climode.*                命令行批量模式
models/
  PP-OCRv5_mobile_det.onnx              检测模型（默认，DB，动态尺寸）
  PP-OCRv5_mobile_rec_static320.onnx    识别模型（默认，输入固定 3x48x320）
  ppocrv5_dict.txt                      PP-OCRv5 字符表（18383 项）
  PP-OCRv4_mobile_det.onnx              检测模型（v5 文件不全时回退）
  en_PP-OCRv4_mobile_rec_static320.onnx 识别模型（回退）
  en_dict.txt                           PP-OCRv4 英文字符表（95 项）
  lexicon.txt                           词典约束词表（可选，存在即启用）
tools/convert_paddle_to_onnx.py         由 Paddle 模型重新导出 ONNX（含 OpenCV 兼容处理）
run.bat                                 设置 DLL 路径后启动
```

## 构建（CMake）

Qt Creator 打开 `CMakeLists.txt`，选择 **Desktop Qt 5.15.2 MinGW 64-bit** 套件，直接构建。

命令行构建（使用 Qt 自带的 CMake 3.30 与 Ninja）：

```bat
cd /d D:\product\opencvOCR
set PATH=D:\soft\Qt\Qt5.12\Tools\Ninja;D:\soft\Qt\Qt5.12\Tools\mingw810_64\bin;D:\soft\Qt\Qt5.12\5.15.2\mingw81_64\bin;%PATH%
D:\soft\Qt\Qt5.12\Tools\CMake_64\bin\cmake.exe -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
D:\soft\Qt\Qt5.12\Tools\CMake_64\bin\cmake.exe --build build -j8
```

CMake 默认使用 `QT5_PREFIX=D:/soft/Qt/Qt5.12/5.15.2/mingw81_64` 和
`OpenCV_DIR=D:/soft/opencv/install`，路径不同时可用 `-D` 覆盖：

```bat
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DQT5_PREFIX=D:/Qt/5.15.2/mingw81_64 -DOpenCV_DIR=D:/opencv/install
```

注意：命令行构建请使用 MinGW 8.1（`Tools\mingw810_64`），不要用 `mingw1310_64`。
生成的可执行文件在 `bin\OcrBoxer.exe`。

## 运行

GUI：

```bat
run.bat
```

默认图片文件夹为 `桌面\test`，输出目录为 `<图片文件夹>\ocr_output`，标注图命名为
`原文件名_ocr.jpg`。

命令行（适合批处理/自测）：

```bat
run.bat --cli --input C:\Users\Administrator\Desktop\test --output D:\out
```

可选参数：`--det`、`--rec`、`--dict` 指定模型，或用环境变量 `OCR_MODELS_DIR` 指向
`models` 目录。

## 词典约束解码（可选）

`models/lexicon.txt` 存在且含有效词条时，识别改用**词典约束的 CTC 前缀束搜索**：
输出只会由词表中的词组合而成（词间可带空格），字母统一输出为大写。适合试纸编码
这类固定词汇的场景。

```
# 每行一个词，不区分大小写，# 开头为注释
OPI
BZO
COC
KRA
PCP
```

- 直接往文件里追加需要的词，重新运行即可生效；
- 删除或重命名 `lexicon.txt` 即恢复自由解码；
- 命令行启动时会打印 `Lexicon constrained decoding: N words`；
- 词表越精简越稳定：形状相近的编码（如 `OPI` / `PCP`）放入同一词表时仍可能
  互相混淆，建议只保留实际会出现的编码。

## 处理流程

1. **工作图准备**：长边小于 960 的小图（如标签特写）先在 LAB 空间做 CLAHE 对比度
   增强，再双三次放大到长边 960；大图保持原图。否则 47px 高的文字会在检测阶段被
   压到 32px 而漏检。
2. **检测**：长边缩放到 960 并补齐到 32 的倍数，按 ImageNet 均值/方差归一化，
   输入 `PP-OCRv5_mobile_det.onnx`（默认；文件不全时回退 v4）得到概率图。
3. **后处理**：阈值 0.3 二值化 → 轮廓 → 最小外接矩形，按框内平均概率过滤（0.6），
   按 `unclip_ratio=1.5` 外扩，坐标映射回工作图。
4. **同行合并**：同一行、垂直重叠足够且水平间距 ≤ 0.8 倍行高的框合并成一个矩形，
   避免 "OPI OPI" 这类文字被拆成碎框而识别失败。
5. **输出框过滤**：按原图像素计算框的宽高，只保留高度 > 20px 且宽度 > 2 倍高度的
   横向文本框；过扁、过高、过小的框直接跳过，不参与识别和绘制。
6. **裁剪**：合并后的目标按矩形裁剪，单个框按四点透视裁剪，都从工作图取
   （小图即放大后的图，保证识别输入有足够像素）。
7. **识别**：高度缩放到 48、宽度等比缩放并右侧补 0 到 320，归一化到 `x/127.5-1`，
   输入 `PP-OCRv5_mobile_rec_static320.onnx`（默认），输出 `[1,40,18385]` 概率。
8. **解码**：只保留 ASCII 字母、数字和空格，其余类别（中文、emoji、标点）按 blank
   处理。未启用词典时用 CTC 贪心解码（去 blank/重复）；启用词典时用束宽 16 的
   词典约束前缀束搜索，失败则退回贪心。置信度取各时间步最大概率的均值；
   置信度 < 0.5、结果为空、或只含单个字符（空格不计）的行被丢弃。
9. **绘制**：坐标映射回原图，红色四边形 + 绿字标签，保存图片并显示在界面上。

## 可调参数

都在 `src/ocrengine.cpp` 顶部的匿名命名空间：

| 参数 | 默认值 | 说明 |
|---|---|---|
| `WORK_MIN_SIDE` | 960 | 工作图最小长边，小图会放大到该尺寸 |
| `WORK_CLAHE_CLIP` | 4.0 | 小图对比度增强强度 |
| `MERGE_GAP_RATIO` | 0.8 | 同行框合并的最大间距（相对行高） |
| `DET_LIMIT_SIDE` | 960 | 检测输入长边 |
| `DET_THRESH` | 0.3 | 概率图二值化阈值 |
| `DET_BOX_THRESH` | 0.6 | 文本框平均分阈值 |
| `DET_UNCLIP_RATIO` | 1.5 | 文本框外扩比例 |
| `REC_IMAGE_WIDTH` | 320 | 识别输入宽度（模型固定） |
| `REC_MIN_SCORE` | 0.5 | 最低识别置信度 |
| `MIN_BOX_HEIGHT` | 20 | 输出框最小高度（原图像素，需严格大于） |
| `MIN_BOX_ASPECT_RATIO` | 2.0 | 输出框最小宽高比（宽度需严格大于高度 × 该值） |
| `LEXICON_BEAM_SIZE` | 16 | 词典约束束搜索宽度 |
| `ASCII_ALNUM_ONLY` | true | 只输出英文字母、数字和空格 |

## 已知限制

- 默认使用 PP-OCRv5 多语言识别模型（字典 18383 项），但解码启用字符白名单，只输出
  ASCII 字母、数字和空格；中文、emoji、标点会被过滤。需要输出其他字符时把
  `src/ocrengine.cpp` 中的 `ASCII_ALNUM_ONLY` 改为 `false`（注意 OpenCV 的
  `cv::putText` 无法绘制中文）。
- 识别模型输入固定 320 宽，超长文本行会被等比压缩；需要更高精度可在
  `tools/convert_paddle_to_onnx.py` 中用 `--width` 导出更宽的模型并同步修改
  `REC_IMAGE_WIDTH`。
- 检测模型 ONNX 动态尺寸可直接用 OpenCV；识别模型因 OpenCV 4.10 对动态 shape 支持
  有限，使用固定宽度版本（转换脚本已处理）。
- 引擎用 `std::ifstream` 读字符表，模型目录请保持纯 ASCII 路径。
- **极小/模糊的艺术字标签**（例如 160×50 的试纸特写，字高只有十几像素）即使能检出，
  识别结果仍可能出错（如 `OPI` 被读成 `PLOPLOP`）。这是移动端识别模型的能力上限：
  优先提供更高分辨率的原图/裁剪图；或换更强的识别模型/用该字体微调；也可通过
  `lexicon.txt` 启用词典约束解码（形状相近的编码仍可能混淆）。
- 启用词典约束后，所有识别结果都会被限制在词表内，不适合同时用来识别普通场景文字；
  处理普通图片时可删除/重命名 `models/lexicon.txt`。
- 构建时务必使用 MinGW 8.1 套件；若 `bin\OcrBoxer.exe` 启动报 `0xC0000139`
  （入口点错误），说明用 `mingw1310_64` 等不匹配编译器重编译过，请清理 build 后按
  上面的 CMake 命令重建。