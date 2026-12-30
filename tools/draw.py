# Copyright 2026 Kyosuke Inoue
# SPDX-License-Identifier: Apache-2.0
"""Draw the board's DET lines. Usage: draw.py LOG IMAGE OUT.png"""
import re
import sys

import cv2
import numpy as np

NAMES = {0: "person"}  # COCO classes that appear in benchmark/main/demo.jpg
img, panels = cv2.imread(sys.argv[2]), []
log = open(sys.argv[1], errors="replace").read()
for part in ("m320", "m416", "m640"):
    im = img.copy()
    for c, s, x1, y1, x2, y2 in re.findall(rf"DET {part} cls=(\d+) score=([\d.]+) box=(-?\d+),(-?\d+),(-?\d+),(-?\d+)", log):
        c, x1, y1, x2, y2 = map(int, (c, x1, y1, x2, y2))
        col = (60, 180, 255) if c else (90, 220, 90)
        cv2.rectangle(im, (x1, y1), (x2, y2), col, 2)
        cv2.putText(im, f"{NAMES.get(c, c)} {float(s):.2f}", (x1 + 3, y1 + 16), 0, 0.5, col, 2)
    cv2.putText(im, part[1:] + "px INT8 on ESP32-P4", (8, 24), 0, 0.65, (0, 0, 255), 2)
    panels.append(im)
cv2.imwrite(sys.argv[3], np.hstack(panels))
