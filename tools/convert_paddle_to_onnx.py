# -*- coding: utf-8 -*-
"""把 Paddle Inference 模型 (inference.json + inference.pdiparams) 转成 ONNX。

依赖（建议单独 venv）:
    pip install paddlepaddle==3.1.0 paddle2onnx onnx onnxruntime

用法:
    python tools/convert_paddle_to_onnx.py \
        --model_dir en_PP-OCRv4_mobile_rec_infer/en_PP-OCRv4_mobile_rec_infer \
        --out_dir onnx --width 320

生成:
    <out_dir>/<name>.onnx             动态宽度，给 onnxruntime 用（与 Paddle 输出一致）
    <out_dir>/<name>_static<width>.onnx  固定宽度，给 OpenCV DNN 用
       (OpenCV 4.10 无法推导本模型的动态 shape，加载时报 Concat/Reshape 错误)
"""
import argparse
import os

import numpy as np
import onnx
import paddle2onnx
from onnx import numpy_helper


def export_onnx(model_dir, out_file):
    paddle2onnx.export(
        model_filename=os.path.join(model_dir, "inference.json"),
        params_filename=os.path.join(model_dir, "inference.pdiparams"),
        save_file=out_file,
        opset_version=11,
        enable_onnx_checker=True,
        optimize_tool="polygraphy",
    )


def _axes(node):
    for attr in node.attribute:
        if attr.name == "axes":
            return list(attr.ints) or list(attr.int)
    return None


def fix_for_opencv(src_file, dst_file, width):
    """修掉 OpenCV DNN 不支持的两处写法，并把输入宽度固定为 width。"""
    model = onnx.load(src_file)
    graph = model.graph
    inits = {t.name: t for t in graph.initializer}
    prod = {o: n for n in graph.node for o in n.output}

    # 1) Reshape 到空 shape（0 维标量）+ Unsqueeze(axis 0)：改成 Reshape 到 [1]，
    #    Unsqueeze 变成恒等。OpenCV 无法读取空 shape 常量。
    for node in graph.node:
        if (node.op_type == "Reshape" and len(node.input) == 2
                and node.input[1] in inits):
            shape = numpy_helper.to_array(inits[node.input[1]])
            if shape.size == 0:
                inits[node.input[1]].CopyFrom(
                    numpy_helper.from_array(np.array([1], dtype=np.int64),
                                            node.input[1]))
                for consumer in (c for c in graph.node if node.output[0] in c.input):
                    if consumer.op_type == "Unsqueeze" and _axes(consumer) == [0]:
                        while len(consumer.attribute):
                            consumer.attribute.pop()
                        consumer.op_type = "Identity"
                        consumer.domain = ""

    # 2) pool -> Unsqueeze(axis 0) -> Add(0) -> Squeeze(axis 0) 是恒等操作，
    #    直接让 pool 的输出顶替 Squeeze 的输出。
    removed = set()
    for add in graph.node:
        if add.op_type != "Add":
            continue
        const = [i for i in add.input if i in inits]
        var = [i for i in add.input if i not in inits]
        if len(const) != 1 or len(var) != 1:
            continue
        if np.any(numpy_helper.to_array(inits[const[0]]) != 0):
            continue
        unsq = prod.get(var[0])
        if unsq is None or unsq.op_type != "Unsqueeze" or _axes(unsq) != [0]:
            continue
        sq = [n for n in graph.node if add.output[0] in n.input]
        if len(sq) != 1 or sq[0].op_type != "Squeeze" or _axes(sq[0]) != [0]:
            continue
        src = prod[unsq.input[0]]
        src.output[0] = sq[0].output[0]
        removed.update({unsq.name, add.name, sq[0].name, const[0]})

    nodes = [n for n in graph.node if n.name not in removed]
    del graph.node[:]
    graph.node.extend(nodes)
    used = {i for n in graph.node for i in n.input}
    inits = [t for t in graph.initializer
             if t.name not in removed or t.name in used]
    del graph.initializer[:]
    graph.initializer.extend(inits)

    # 3) 固定输入形状 [1, 3, 48, width]
    inp = graph.input[0].type.tensor_type.shape.dim
    inp[0].dim_value = 1
    inp[0].ClearField("dim_param")
    inp[3].dim_value = width
    inp[3].ClearField("dim_param")

    onnx.checker.check_model(model)
    onnx.save(model, dst_file)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--model_dir", required=True,
                        help="包含 inference.json / inference.pdiparams 的目录")
    parser.add_argument("--out_dir", default="onnx")
    parser.add_argument("--name", default=None, help="输出文件名前缀")
    parser.add_argument("--width", type=int, default=320,
                        help="OpenCV 版本使用的固定输入宽度")
    args = parser.parse_args()

    name = args.name or os.path.basename(os.path.normpath(args.model_dir))
    os.makedirs(args.out_dir, exist_ok=True)
    dynamic = os.path.join(args.out_dir, name + ".onnx")
    static = os.path.join(args.out_dir, f"{name}_static{args.width}.onnx")

    export_onnx(args.model_dir, dynamic)
    fix_for_opencv(dynamic, static, args.width)
    print("动态宽度 (onnxruntime):", dynamic)
    print("固定宽度 (OpenCV DNN):", static)


if __name__ == "__main__":
    main()