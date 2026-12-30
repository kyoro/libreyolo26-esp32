# Copyright 2026 Kyosuke Inoue
# SPDX-License-Identifier: Apache-2.0
"""LibreYOLO26n -> static ONNX that ends at the six raw head convolutions.

Box decoding, sigmoid and NMS are cheap on the CPU and bad for INT8, so they are cut off.
Usage: export_onnx.py OUT_DIR SIZE [SIZE ...]
"""
import collections
import sys
from pathlib import Path

import numpy as np
import onnx
from onnx import numpy_helper
from libreyolo import LibreYOLO
from onnxsim import simplify

HEADS = {f"/box_towers.{i}.2/Conv_output_0": f"box{i}" for i in range(3)}
HEADS |= {f"/cls_preds.{i}/Conv_output_0": f"score{i}" for i in range(3)}


def pad_stem(graph, lanes=16):
    """Pad the 24 output channels of the first convolution to 32 with zero filters.

    ESP-DL computes 16 output channels at a time and is very slow on the rest. The second
    convolution gets zero weights for the new channels, so the result does not change.
    """
    init = {i.name: i for i in graph.graph.initializer}
    c1, c2 = [n for n in graph.graph.node if n.op_type == "Conv"][:2]
    assert "stem/c1" in c1.name and "stem/c2" in c2.name
    extra = -init[c1.input[1]].dims[0] % lanes
    for name, axis in ((c1.input[1], 0), (c1.input[2], 0), (c2.input[1], 1)):
        w = numpy_helper.to_array(init[name])
        width = [(0, 0)] * w.ndim
        width[axis] = (0, extra)
        init[name].CopyFrom(numpy_helper.from_array(np.pad(w, width), name))
    del graph.graph.value_info[:]


out = Path(sys.argv[1])
model = LibreYOLO("LibreYOLO26n.pt")
for size in map(int, sys.argv[2:]):
    path = model.export(format="onnx", imgsz=size)
    graph, ok = simplify(onnx.load(path), overwrite_input_shapes={"images": [1, 3, size, size]})
    assert ok
    graph = onnx.shape_inference.infer_shapes(graph)
    cut = out / f"n_{size}.onnx"
    full = out / f"n_{size}_full.onnx"
    onnx.save(graph, full)
    onnx.utils.extract_model(str(full), str(cut), ["images"], list(HEADS))
    graph = onnx.load(cut)
    for node in graph.graph.node:
        node.output[:] = [HEADS.get(o, o) for o in node.output]
    for o in graph.graph.output:
        o.name = HEADS[o.name]
    pad_stem(graph)
    graph = onnx.shape_inference.infer_shapes(graph)
    onnx.checker.check_model(graph)
    onnx.save(graph, cut)
    print(cut, [(o.name, [d.dim_value for d in o.type.tensor_type.shape.dim]) for o in graph.graph.output])
    print(collections.Counter(n.op_type for n in graph.graph.node))
