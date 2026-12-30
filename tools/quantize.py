# Copyright 2026 Kyosuke Inoue
# SPDX-License-Identifier: Apache-2.0
"""INT8 post-training quantization with ESP-PPQ -> .espdl

Usage: quantize.py ONNX OUT.espdl CALIB_LIST.txt SIZE [--algo kl|percentile|minmax] [--int16 op,op] [--tqt STEPS] [--eq STEPS] [--n IMAGES] [--test-values]
"""
import argparse
from pathlib import Path

import torch
from esp_ppq import QuantizationSettingFactory
import esp_ppq.lib as PFL
from esp_ppq.api import espdl_quantize_onnx, get_target_platform
from esp_ppq.core import TargetPlatform
from esp_ppq.api.espdl_interface import generate_test_value

from common import load, parse_size

p = argparse.ArgumentParser()
p.add_argument("onnx"), p.add_argument("out"), p.add_argument("calib"), p.add_argument("size", type=parse_size)
p.add_argument("--algo", default="percentile")
p.add_argument("--int16", default="", help="comma separated op names, or 'heads'")
p.add_argument("--eq", type=int, default=0, help="cross-layer equalization iterations")
p.add_argument("--tqt", type=int, default=0)
p.add_argument("--n", type=int, default=128)
p.add_argument("--test-values", action="store_true")
a = p.parse_args()
torch.manual_seed(0)

paths = Path(a.calib).read_text().split()[: a.n]
batches = [torch.from_numpy(load(q, a.size)[0])[None] for q in paths]

s = QuantizationSettingFactory.espdl_setting()
s.quantize_activation_setting.calib_algorithm = a.algo
heads = [f"/box_towers.{i}.2/Conv" for i in range(3)] + [f"/cls_preds.{i}/Conv" for i in range(3)]
picked = [o for o in a.int16.split(",") if o]
if "heads" in picked:
    picked.remove("heads")
    picked += heads
for op in picked:
    s.dispatching_table.append(op, get_target_platform("esp32p4", 16))
if a.eq:
    s.equalization = True
    e = s.equalization_setting
    e.iterations, e.value_threshold, e.opt_level = a.eq, 0.5, 2
if a.tqt:
    s.tqt_optimization = True
    t = s.tqt_optimization_setting
    t.lr, t.steps, t.block_size, t.is_scale_trainable = 1e-5, a.tqt, 4, True
    t.gamma = t.int_lambda = 0.0
    t.collecting_device = "cpu"

graph = espdl_quantize_onnx(
    onnx_import_file=a.onnx, espdl_export_file=a.out, calib_dataloader=batches, calib_steps=len(batches),
    input_shape=[1, 3, *a.size], inputs=[batches[0]], target="esp32p4", num_of_bits=8,
    setting=s, device="cpu", error_report=False, skip_export=True, verbose=0,
)
# Exporting rewrites the graph, so keep a copy for evaluate.py first.
PFL.Exporter(platform=TargetPlatform.NATIVE).export(a.out.replace(".espdl", ".native"), graph)
values = generate_test_value(graph, "cpu", [batches[0]], None) if a.test_values else None
PFL.Exporter(platform=get_target_platform("esp32p4", 8)).export(
    file_path=a.out, graph=graph, values_for_test=values, export_config=True
)
