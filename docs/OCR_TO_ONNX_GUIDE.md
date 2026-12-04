# PP-OCRv4/v5 Paddle 模型转 ONNX 完整手册

> 目标：把下载到的 Paddle Inference 模型（`inference.json` + `inference.pdiparams`）转成 OpenCV DNN 能直接加载的 ONNX，并放进本项目的 `models/` 目录。
>
> 照着本文从头做一遍，你可以独立复现 `models/` 里的全部文件。

---

## 0. 先看最终产物对照表

| 原始模型目录 | 转换出的动态 ONNX | 转换出的固定宽 ONNX | 字符表 | 最终放入 `models/` |
|---|---|---|---|---|
| `PP-OCRv4_mobile_det_infer/` | `PP-OCRv4_mobile_det.onnx` | （不使用） | 无 | `PP-OCRv4_mobile_det.onnx` |
| `en_PP-OCRv4_mobile_rec_infer/` | `en_PP-OCRv4_mobile_rec.onnx` | `en_PP-OCRv4_mobile_rec_static320.onnx` | `en_dict.txt` | `en_PP-OCRv4_mobile_rec_static320.onnx`、`en_dict.txt` |
| `PP-OCRv5_mobile_det_infer/` | `PP-OCRv5_mobile_det.onnx` | （不使用） | 无 | `PP-OCRv5_mobile_det.onnx` |
| `PP-OCRv5_mobile_rec_infer/` | `PP-OCRv5_mobile_rec.onnx` | `PP-OCRv5_mobile_rec_static320.onnx` | `ppocrv5_dict.txt` | `PP-OCRv5_mobile_rec_static320.onnx`、`ppocrv5_dict.txt` |

文件名不是随便起的：程序在 [src/modelpaths.cpp](../src/modelpaths.cpp#L52-L68) 里按这些**精确文件名**查找模型。改名会导致找不到模型、自动退回 v4。

---

## 1. 为什么要转，为什么要转两次

### 1.1 Paddle → ONNX

PaddleOCR 官方发布的是 **Paddle Inference** 格式：

```
inference.json      模型结构（Paddle 3.x 的 PIR 格式）
inference.pdiparams 模型权重
inference.yml       预处理/后处理配置（转 ONNX 不需要，但提取字典时有用）
```

C++ 里用的是 **OpenCV DNN**，它不认识 Paddle 格式，只认 ONNX。`paddle2onnx` 就是把静态图从 Paddle 翻译成 ONNX 的工具。

### 1.2 为什么识别模型要「动态」和「固定宽」两个版本

- **动态版**：输入宽度是变量（如 `[1, 3, 48, ?]`），ONNX Runtime 用起来最灵活。
- **固定宽版**：输入固定为 `[1, 3, 48, 320]`。

OpenCV 4.10 的 DNN 模块对动态 shape 支持有限。直接加载动态识别模型时，会在图里的 `Reshape.49` 节点报错（该节点要把张量 reshape 成空 shape，OpenCV 读不了这种常量）。

所以项目里的做法是：

```
检测模型：用动态版（OpenCV 能正常处理检测图的动态 H/W）
识别模型：用固定宽 320 版（避开 OpenCV 的动态 shape 缺陷）
```

固定宽版本由 [tools/convert_paddle_to_onnx.py](../tools/convert_paddle_to_onnx.py) 在导出后做图改写得到，不是重新训练。

---

## 2. 准备 Python 环境

### 2.1 版本选择（很重要）

本项目实际使用的版本：

| 组件 | 版本 | 说明 |
|---|---|---|
| Python | 3.10.10 | 64 位 Windows |
| paddlepaddle | **3.1.0** | CPU 版即可 |
| paddle2onnx | **2.1.0** | 转换工具 |
| onnx | 1.17.0 | 模型读写与校验 |
| onnxruntime | 1.23.2 | 验证 ONNX 能否推理 |
| opset | 11 | 转换时指定 |

踩过的坑：

- `paddlepaddle 3.0.0` 会被 paddle2onnx 拒绝，提示要求 `>= 3.0.0.dev20250426`；
- `paddlepaddle 3.2.2` 在本机出现 DLL 加载失败；
- 最终锁定 **3.1.0**，转换和推理都正常。

### 2.2 创建虚拟环境并安装

在项目根目录打开 `cmd.exe`：

```bat
cd /d D:\product\opencvOCR

py -3.10 -m venv .venv_p2o

.venv_p2o\Scripts\python.exe -m pip install --upgrade pip

.venv_p2o\Scripts\pip.exe install paddlepaddle==3.1.0 paddle2onnx==2.1.0 onnx==1.17.0 onnxruntime==1.23.2
```

> 如果 `py -3.10` 找不到，先用 `py -0p` 查看已安装的 Python，换成对应的启动方式。
> 虚拟环境目录 `.venv_p2o/` 已被 `.gitignore` 忽略，不会提交。

### 2.3 验证安装

```bat
.venv_p2o\Scripts\python.exe -c "import paddle, paddle2onnx, onnx, onnxruntime; print(paddle.__version__, paddle2onnx.__version__, onnx.__version__, onnxruntime.__version__)"
```

预期输出：

```
3.1.0 2.1.0 1.17.0 1.23.2
```

---

## 3. 下载并解压 Paddle 模型

### 3.1 去哪里下载

官方入口：

- PaddleOCR 仓库：<https://github.com/PaddlePaddle/PaddleOCR>
- PaddleOCR 模型列表（v4 在 2.x 文档中）：搜索模型名 `PP-OCRv4_mobile_det`、`en_PP-OCRv4_mobile_rec`
- PaddleOCR 3.x / PaddleX 模型库（v5）：搜索模型名 `PP-OCRv5_mobile_det`、`PP-OCRv5_mobile_rec`

下载名字里带 `infer` 的推理模型压缩包（通常是 `*_infer.tar`），不要下载训练模型。

> 模型列表的页面路径会随官方文档改版变化，认准**模型名称**即可。本文转换的是：
> - v4 检测：`PP-OCRv4_mobile_det`
> - v4 英文识别：`en_PP-OCRv4_mobile_rec`
> - v5 检测：`PP-OCRv5_mobile_det`
> - v5 多语言识别：`PP-OCRv5_mobile_rec`

### 3.2 解压后的目录结构

把每个压缩包解压到项目根目录，并保证 `inference.json` 和 `inference.pdiparams` 在目录的第一层：

```
D:\product\opencvOCR\
├─ PP-OCRv4_mobile_det_infer\
│   ├─ inference.json
│   ├─ inference.pdiparams
│   └─ inference.yml
├─ en_PP-OCRv4_mobile_rec_infer\
│   ├─ inference.json
│   ├─ inference.pdiparams
│   └─ inference.yml
├─ PP-OCRv5_mobile_det_infer\
│   ├─ inference.json
│   ├─ inference.pdiparams
│   └─ inference.yml
└─ PP-OCRv5_mobile_rec_infer\
    ├─ inference.json
    ├─ inference.pdiparams
    └─ inference.yml
```

如果解压后多套了一层同名目录（常见），把里层文件移到外层。本文后面的命令都假设文件在**第一层**。

这些原始目录已被 `.gitignore` 忽略，不需要提交；提交的是转换后的 ONNX 和字典。

### 3.3 确认一下文件

```bat
dir PP-OCRv5_mobile_rec_infer
```

至少要有 `inference.json` 和 `inference.pdiparams`。

> 如果你拿到的是旧格式 `inference.pdmodel`（而不是 `.json`），本脚本不能直接用。旧模型需要把脚本里的 `model_filename` 改成 `.pdmodel`，或使用支持旧格式的 paddle2onnx 版本。本文的四个模型都是 PIR（`.json`）格式。

---

## 4. 转换脚本做了什么

脚本位置：[tools/convert_paddle_to_onnx.py](../tools/convert_paddle_to_onnx.py)。核心只有两步。

### 4.1 第一步：导出动态 ONNX

```python
paddle2onnx.export(
    model_filename="inference.json",
    params_filename="inference.pdiparams",
    save_file="<name>.onnx",
    opset_version=11,
    enable_onnx_checker=True,
    optimize_tool="polygraphy",
)
```

- `opset_version=11`：兼容性较好的算子集版本；
- `enable_onnx_checker=True`：导出后立刻做结构校验，结构不合法会直接报错；
- `optimize_tool="polygraphy"`：对图做一轮优化。

输出：`onnx/<name>.onnx`，输入宽度是动态的。

### 4.2 第二步：改写图，生成 OpenCV 可用的固定宽版本

`fix_for_opencv()` 做三处修改：

#### 修改 1：空 shape 的 Reshape

原图里有节点把张量 reshape 成「空 shape」（0 维标量），后面再 `Unsqueeze(axis=0)`。OpenCV 读不了空 shape 的常量。

脚本把它改成：

```
Reshape 的目标 shape 从 [] 改成 [1]
后面的 Unsqueeze(axis=0) 改成 Identity（恒等操作）
```

#### 修改 2：删除恒等操作链

原图里有这样一条链：

```
pool → Unsqueeze(axis=0) → Add(0) → Squeeze(axis=0)
```

它是「先加一维、加 0、再减一维」，数学上等于什么都没做。脚本直接让 `pool` 的输出顶替 `Squeeze` 的输出，把这几个节点和常量删掉。

#### 修改 3：固定输入形状

```python
输入 shape = [1, 3, 48, 320]
```

宽度固定为 320，正好对上项目里 `REC_IMAGE_WIDTH = 320`。

改完后再次 `onnx.checker.check_model()`，然后保存为 `<name>_static320.onnx`。

---

## 5. 手把手执行转换

以下命令都在项目根目录执行（`D:\product\opencvOCR`）。

### 5.1 检测模型 v4

```bat
.venv_p2o\Scripts\python.exe tools\convert_paddle_to_onnx.py ^
    --model_dir PP-OCRv4_mobile_det_infer ^
    --out_dir onnx ^
    --name PP-OCRv4_mobile_det
```

输出：

```
动态宽度 (onnxruntime): onnx\PP-OCRv4_mobile_det.onnx
固定宽度 (OpenCV DNN): onnx\PP-OCRv4_mobile_det_static320.onnx
```

**只使用动态版** `PP-OCRv4_mobile_det.onnx`。检测模型输入是 `[N, 3, H, W]`，OpenCV 能处理动态 H/W；固定宽版对检测没有意义，脚本顺手生成而已，忽略它。

### 5.2 检测模型 v5

```bat
.venv_p2o\Scripts\python.exe tools\convert_paddle_to_onnx.py ^
    --model_dir PP-OCRv5_mobile_det_infer ^
    --out_dir onnx ^
    --name PP-OCRv5_mobile_det
```

同样只取 `onnx\PP-OCRv5_mobile_det.onnx`。

### 5.3 英文识别模型 v4

```bat
.venv_p2o\Scripts\python.exe tools\convert_paddle_to_onnx.py ^
    --model_dir en_PP-OCRv4_mobile_rec_infer ^
    --out_dir onnx ^
    --name en_PP-OCRv4_mobile_rec ^
    --width 320
```

输出：

```
动态宽度 (onnxruntime): onnx\en_PP-OCRv4_mobile_rec.onnx
固定宽度 (OpenCV DNN): onnx\en_PP-OCRv4_mobile_rec_static320.onnx
```

**使用固定宽版** `en_PP-OCRv4_mobile_rec_static320.onnx`。

### 5.4 多语言识别模型 v5

```bat
.venv_p2o\Scripts\python.exe tools\convert_paddle_to_onnx.py ^
    --model_dir PP-OCRv5_mobile_rec_infer ^
    --out_dir onnx ^
    --name PP-OCRv5_mobile_rec ^
    --width 320
```

输出：

```
动态宽度 (onnxruntime): onnx\PP-OCRv5_mobile_rec.onnx
固定宽度 (OpenCV DNN): onnx\PP-OCRv5_mobile_rec_static320.onnx
```

**使用固定宽版** `PP-OCRv5_mobile_rec_static320.onnx`。

### 5.5 复制到 `models/`

```bat
copy /Y onnx\PP-OCRv4_mobile_det.onnx              models\
copy /Y onnx\en_PP-OCRv4_mobile_rec_static320.onnx models\
copy /Y onnx\PP-OCRv5_mobile_det.onnx              models\
copy /Y onnx\PP-OCRv5_mobile_rec_static320.onnx    models\
```

完成后 `models/` 应该包含：

```
models\
├─ PP-OCRv4_mobile_det.onnx
├─ en_PP-OCRv4_mobile_rec_static320.onnx
├─ en_dict.txt
├─ PP-OCRv5_mobile_det.onnx
├─ PP-OCRv5_mobile_rec_static320.onnx
├─ ppocrv5_dict.txt
└─ lexicon.txt              （可选，词典约束解码用）
```

`onnx/` 是转换中间目录，已被 `.gitignore` 忽略，可以保留也可以删除。

---

## 6. 字符表（字典）怎么来

识别模型的输出是「每个时间步对每个字符类别的概率」。**类别顺序必须和字典严格一致**，否则会把 A 识别成 B。

项目里的类别结构（见 [src/ocrengine.cpp:498-522](../src/ocrengine.cpp#L498-L522)）：

```
索引 0        = ""    CTC blank
索引 1..N     = 字典文件第 1..N 行
索引 N+1      = " "   PaddleOCR 的 use_space_char 追加空格
```

### 6.1 v4 英文字典：`en_dict.txt`

直接使用 PaddleOCR 仓库里的英文识别字典（通常在 `ppocr/utils/en_dict.txt`），保存为 `models/en_dict.txt`。

本项目里的文件共 **95 行**，内容依次是：

```
0 1 2 3 4 5 6 7 8 9
A B C ... Z
a b c ... z
常见英文标点
最后一行是一个空格
```

类别数 = 1（blank） + 95 + 1（追加空格） = **97**，与模型输出 `[1, 40, 97]` 对上。

### 6.2 v5 字典：`ppocrv5_dict.txt`

v5 的字典可以直接从模型自带的 `inference.yml` 里提取。把下面的代码保存成临时文件 `tools/extract_dict.py`：

```python
# -*- coding: utf-8 -*-
"""从 PP-OCR 的 inference.yml 提取 PostProcess.character_dict。"""
import sys

src, dst = sys.argv[1], sys.argv[2]
chars = []
in_dict = False

with open(src, encoding="utf-8") as file:
    for raw in file:
        line = raw.rstrip("\r\n")
        if line.strip() == "character_dict:":
            in_dict = True
            continue
        if not in_dict:
            continue
        if line.startswith("  - "):
            # 注意：不能用 strip()，第一行是全角空格 U+3000
            chars.append(line[4:])
        elif line.strip():
            break

with open(dst, "w", encoding="utf-8", newline="\n") as file:
    for char in chars:
        file.write(char + "\n")

print("字符数:", len(chars))
```

执行：

```bat
.venv_p2o\Scripts\python.exe tools\extract_dict.py PP-OCRv5_mobile_rec_infer\inference.yml models\ppocrv5_dict.txt
```

预期输出：

```
字符数: 18383
```

生成的文件第一行是**全角空格**（U+3000），这是正常的，不要删，也不要用会去掉首尾空白的解析方式。

类别数 = 1（blank） + 18383 + 1（追加空格） = **18385**，与模型输出 `[1, 40, 18385]` 对上。

> 之前的一个坑：用 Python 的 `strip()` 读字典会把全角空格 U+3000 当成空白去掉，导致少一行（18382），后面所有类别整体错位。正确做法是用 `rstrip("\r\n")`。

### 6.3 `lexicon.txt`（可选）

这是项目自己的词典约束词表，不是模型文件。每行一个词，放在 `models/` 下即可生效；删除或改名就恢复自由解码。与 ONNX 转换无关。

---

## 7. 验证转换结果

### 7.1 结构校验

脚本内部已经调用了 `onnx.checker.check_model()`。也可以手动再查：

```bat
.venv_p2o\Scripts\python.exe -c "import onnx; onnx.checker.check_model(r'models\PP-OCRv5_mobile_rec_static320.onnx'); print('OK')"
```

### 7.2 查看输入/输出形状

```bat
.venv_p2o\Scripts\python.exe -c "import onnx; m=onnx.load(r'models\PP-OCRv5_mobile_rec_static320.onnx'); print([d.dim_value or d.dim_param for d in m.graph.input[0].type.tensor_type.shape.dim]); print([d.dim_value or d.dim_param for d in m.graph.output[0].type.tensor_type.shape.dim])"
```

预期结果：

| 模型 | 输入 | 输出 |
|---|---|---|
| `PP-OCRv4_mobile_det.onnx` | `[N, 3, H, W]` 动态 | `[N, 1, H, W]` 动态 |
| `PP-OCRv5_mobile_det.onnx` | `[N, 3, H, W]` 动态 | `[N, 1, H, W]` 动态 |
| `en_PP-OCRv4_mobile_rec_static320.onnx` | `[1, 3, 48, 320]` | `[1, ?, 97]` |
| `PP-OCRv5_mobile_rec_static320.onnx` | `[1, 3, 48, 320]` | `[1, ?, 18385]` |

### 7.3 用 ONNX Runtime 空跑一次

识别模型：

```bat
.venv_p2o\Scripts\python.exe -W ignore -c "import onnxruntime as ort, numpy as np; s=ort.InferenceSession(r'models\PP-OCRv5_mobile_rec_static320.onnx', providers=['CPUExecutionProvider']); n=s.get_inputs()[0].name; print(s.run(None,{n:np.zeros((1,3,48,320),np.float32)})[0].shape)"
```

预期：

```
(1, 40, 18385)
```

检测模型：

```bat
.venv_p2o\Scripts\python.exe -W ignore -c "import onnxruntime as ort, numpy as np; s=ort.InferenceSession(r'models\PP-OCRv5_mobile_det.onnx', providers=['CPUExecutionProvider']); n=s.get_inputs()[0].name; print(s.run(None,{n:np.zeros((1,3,320,320),np.float32)})[0].shape)"
```

预期：

```
(1, 1, 320, 320)
```

### 7.4 用 OpenCV 加载（项目自身验证）

最直接的验证就是跑项目：

```bat
run.bat --cli --input C:\Users\Administrator\Desktop\test --output D:\ocr_check
```

正常会打印：

```
Det: ...\models\PP-OCRv5_mobile_det.onnx
Rec: ...\models\PP-OCRv5_mobile_rec_static320.onnx
Dict: ...\models\ppocrv5_dict.txt
```

然后逐张输出框数量和识别文字。如果 OpenCV 加载失败，会在这里直接报错。

### 7.5 数值一致性（转换时实测）

转换时用同一输入分别跑 Paddle Inference 和 ONNX Runtime，比较最大绝对误差：

| 模型 | 最大绝对误差 |
|---|---|
| v4 识别 | ≈ 4.8e-7 |
| v5 识别 | ≈ 1.03e-5 |
| OpenCV 固定宽版 vs ONNX Runtime | ≈ 1.33e-5 |

误差都在浮点计算正常范围内，可以认为转换没有改变模型行为。

---

## 8. 常见问题

| 现象 | 原因 | 解决 |
|---|---|---|
| 安装或导入 paddle 时报 DLL load failed | paddlepaddle 版本与本机运行库不匹配（本机 3.2.2 出现过） | 卸载后安装 `paddlepaddle==3.1.0` |
| paddle2onnx 提示 paddlepaddle 版本过低（要求 `>=3.0.0.dev20250426`） | 用了 3.0.0 正式版 | 升级到 3.1.0 |
| `paddle2onnx.export` 报找不到 `inference.json` | 解压后多了一层目录，或模型是旧 `.pdmodel` 格式 | 进到真正包含 `inference.json` 的目录；旧格式需另处理 |
| OpenCV 加载识别模型时报 `Reshape` / 空 shape 错误 | 用了动态宽度版 | 改用 `*_static320.onnx` |
| 程序能跑但识别结果全是乱码/错位 | 字典与模型不匹配，或字典首行被误删 | 使用同模型目录下的字典；v5 保留 U+3000 首行；不要 `strip()` |
| 输出类别数不对（不是 97 / 18385） | 字典行数不对 | v4 英文应为 95 行，v5 应为 18383 行；类别数 = 1 + 行数 + 1 |
| 检测模型转了固定宽版，效果变差 | 检测输入被固定成 320 宽，长图被压缩 | 检测只用动态版 |
| 复制进 `models/` 后程序还是用 v4 | 文件名不对，`ResolveDefaultModels()` 找不到完整 v5 三件套 | 严格按第 5.5 节的文件名复制 |
| 运行 exe 报缺少 DLL | PATH 没包含 OpenCV/Qt 的 bin | 用 `run.bat` 启动，或按 README 设置 PATH |

---

## 9. 从头复现检查清单

- [ ] 安装 Python 3.10，创建 `.venv_p2o`
- [ ] 安装 `paddlepaddle==3.1.0`、`paddle2onnx==2.1.0`、`onnx==1.17.0`、`onnxruntime==1.23.2`
- [ ] 下载并解压四个 `*_infer` 模型，确认 `inference.json` + `inference.pdiparams` 在第一层
- [ ] 运行 4 条转换命令，得到 4 个动态 ONNX 和 2 个 `_static320.onnx`
- [ ] 把 2 个检测动态版、2 个识别固定宽版复制到 `models/`
- [ ] 准备 `en_dict.txt`（95 行）和 `ppocrv5_dict.txt`（18383 行）
- [ ] 用 ONNX Runtime 验证输出 shape：识别 97 / 18385，检测 `[1,1,H,W]`
- [ ] 用 `run.bat --cli` 跑一遍真实图片，确认能识别、能出框
- [ ] 提交时不要提交 `onnx/`、原始 `*_infer/`、`.venv_p2o/`（`.gitignore` 已处理）

---

## 10. 相关文件

| 文件 | 作用 |
|---|---|
| [tools/convert_paddle_to_onnx.py](../tools/convert_paddle_to_onnx.py) | 导出 ONNX + 生成 OpenCV 固定宽版 |
| [src/modelpaths.cpp](../src/modelpaths.cpp#L52-L68) | 默认模型查找顺序（v5 优先，回退 v4） |
| [src/ocrengine.cpp](../src/ocrengine.cpp#L483-L526) | 加载 ONNX、构建字符表、读取词典 |
| `models/` | 最终运行所需模型与字典 |