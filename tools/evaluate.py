# Copyright 2026 Kyosuke Inoue
# SPDX-License-Identifier: Apache-2.0
"""COCO mAP on a list of val2017 images, for a float ONNX or an ESP-PPQ simulated INT8 graph.

Usage: evaluate.py MODEL(.onnx|.native) SIZE LIST.txt INSTANCES.json [--workers N] [--classes 0,14]
--classes names the COCO classes behind the outputs of a model with fewer classes.
"""
import argparse
import contextlib
import io
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import numpy as np

from common import OUTPUTS, decode, load, parse_size

CAT = [c for c in range(1, 91) if c not in (12, 26, 29, 30, 45, 66, 68, 69, 71, 83)]


def chunk(args):
    model, size, paths, cat = args
    if model.endswith(".onnx"):
        import onnxruntime as ort

        o = ort.SessionOptions()
        o.intra_op_num_threads = 1
        sess = ort.InferenceSession(model, o, providers=["CPUExecutionProvider"])
        run = lambda x: sess.run(OUTPUTS, {"images": x})
    else:
        import torch
        from esp_ppq.api import load_native_graph
        from esp_ppq.executor import TorchExecutor

        torch.set_num_threads(1)
        graph = load_native_graph(model)
        ex, names = TorchExecutor(graph, device="cpu"), list(graph.outputs)
        order = [names.index(n) for n in OUTPUTS]

        def run(x):
            with torch.no_grad():
                y = ex.forward(torch.from_numpy(x))
            return [y[i].numpy() for i in order]

    res = []
    for p in paths:
        x, meta = load(p, size)
        for x1, y1, x2, y2, s, c in decode([o[0] for o in run(x[None])], meta).tolist():
            res.append(dict(image_id=int(Path(p).stem), category_id=cat[int(c)], bbox=[x1, y1, x2 - x1, y2 - y1], score=s))
    return res


if __name__ == "__main__":
    p = argparse.ArgumentParser()
    p.add_argument("model"), p.add_argument("size", type=parse_size), p.add_argument("list"), p.add_argument("ann")
    p.add_argument("--workers", type=int, default=4)
    p.add_argument("--classes", type=lambda t: [int(c) for c in t.split(",")])
    a = p.parse_args()
    cat = [CAT[c] for c in a.classes] if a.classes else CAT
    paths = Path(a.list).read_text().split()
    with ProcessPoolExecutor(a.workers) as pool:
        res = sum(pool.map(chunk, [(a.model, a.size, paths[i :: a.workers], cat) for i in range(a.workers)]), [])
    from pycocotools.coco import COCO
    from pycocotools.cocoeval import COCOeval

    with contextlib.redirect_stdout(io.StringIO()):
        gt = COCO(a.ann)
        e = COCOeval(gt, gt.loadRes(res), "bbox")
        e.params.imgIds = [int(Path(q).stem) for q in paths]
        if a.classes:
            e.params.catIds = sorted(cat)
        e.evaluate(), e.accumulate(), e.summarize()
    if a.classes:
        ap = e.eval["precision"][:, :, :, 0, 2]
        for k, c in enumerate(e.params.catIds):
            v = ap[:, :, k]
            print(f"  {gt.cats[c]['name']}: AP50-95={v[v > -1].mean():.4f} AP50={v[0][v[0] > -1].mean():.4f}")
    print(f"MAP {Path(a.model).name} size={a.size[0]}x{a.size[1]} n={len(paths)} mAP50-95={e.stats[0]:.4f} mAP50={e.stats[1]:.4f}", flush=True)
