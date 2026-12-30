# Copyright 2026 Kyosuke Inoue
# SPDX-License-Identifier: Apache-2.0
"""Fine-tune LibreYOLO26n. Usage: train.py DATA.yaml SIZE EPOCHS NAME [WEIGHTS]

Result: runs/NAME/weights/best.pt
"""
import sys

import torch.utils.data._utils as loader_utils
from libreyolo import LibreYOLO

# On macOS the data loader's workers do not exit by themselves, and PyTorch waits up to 5 s
# for each of them after every epoch.
loader_utils.MP_STATUS_CHECK_INTERVAL = 0.2

if __name__ == "__main__":
    data, size, epochs, name = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]), sys.argv[4]
    weights = sys.argv[5] if len(sys.argv) > 5 else "LibreYOLO26n.pt"
    LibreYOLO(weights).train(
        data=data, imgsz=size, epochs=epochs, batch=32, lr0=5.66e-4, workers=10, warmup_epochs=1,
        no_aug_epochs=max(1, epochs // 6), eval_interval=5, project="runs", name=name, exist_ok=True,
    )
