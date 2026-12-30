# Copyright 2026 Kyosuke Inoue
# SPDX-License-Identifier: Apache-2.0
#
# Letterboxing and box decoding follow libreyolo, MIT License,
# Copyright (c) 2024 Libre YOLO Contributors. See licenses/libreyolo-LICENSE.txt.
"""Shared pre/post-processing. Mirrors libreyolo's letterbox and box decoding."""
import cv2
import numpy as np

STRIDES = (8, 16, 32)
OUTPUTS = ["box0", "box1", "box2", "score0", "score1", "score2"]


def parse_size(text: str):
    """"320" is a square, "192x256" is height x width. Returns (height, width)."""
    h, _, w = text.partition("x")
    return int(h), int(w or h)


def letterbox(rgb: np.ndarray, size):
    H, W = size
    h, w = rgb.shape[:2]
    r = min(H / h, W / w)
    nh, nw = max(1, round(h * r)), max(1, round(w * r))
    left, top = (W - nw) // 2, (H - nh) // 2
    if (nh, nw) != (h, w):
        rgb = cv2.resize(rgb, (nw, nh), interpolation=cv2.INTER_LINEAR)
    canvas = np.full((H, W, 3), 114, np.uint8)
    canvas[top : top + nh, left : left + nw] = rgb
    return canvas, r, left, top


def load(path, size):
    """Returns CHW float32 in [0, 1] and (ratio, left, top, height, width)."""
    rgb = cv2.imread(str(path), cv2.IMREAD_COLOR)[..., ::-1]
    canvas, r, left, top = letterbox(rgb, size)
    chw = np.ascontiguousarray(canvas.transpose(2, 0, 1), np.float32) / 255.0
    return chw, (r, left, top, *rgb.shape[:2])


def nms(boxes, scores, thr):
    order, keep = scores.argsort()[::-1], []
    area = (boxes[:, 2] - boxes[:, 0]) * (boxes[:, 3] - boxes[:, 1])
    while order.size:
        i, order = order[0], order[1:]
        keep.append(i)
        lt = np.maximum(boxes[i, :2], boxes[order, :2])
        rb = np.minimum(boxes[i, 2:], boxes[order, 2:])
        inter = np.prod(np.clip(rb - lt, 0, None), axis=1)
        order = order[inter / (area[i] + area[order] - inter + 1e-9) <= thr]
    return keep


def decode(outs, meta, conf=0.001, iou=0.7, max_det=300):
    """outs: six arrays [C, H, W] in OUTPUTS order. Returns [N, 6] x1 y1 x2 y2 score cls."""
    r, left, top, h, w = meta
    boxes, scores, classes = [], [], []
    for box, logit, stride in zip(outs[:3], outs[3:], STRIDES):
        prob = 1 / (1 + np.exp(-logit.astype(np.float32).clip(-80, 80)))
        c, y, x = np.nonzero(prob > conf)
        d = box[:, y, x]
        cx, cy = x + 0.5, y + 0.5
        boxes.append(np.stack([cx - d[0], cy - d[1], cx + d[2], cy + d[3]], 1) * stride)
        scores.append(prob[c, y, x])
        classes.append(c)
    boxes, scores, classes = map(np.concatenate, (boxes, scores, classes))
    if len(scores) > 3000:
        top_k = scores.argsort()[::-1][:3000]
        boxes, scores, classes = boxes[top_k], scores[top_k], classes[top_k]
    if not len(scores):
        return np.zeros((0, 6), np.float32)
    keep = nms(boxes + classes[:, None] * 8192.0, scores, iou)[:max_det]
    boxes = (boxes[keep] - [left, top, left, top]) / r
    boxes = boxes.clip(0, [w, h, w, h])
    return np.concatenate([boxes, scores[keep, None], classes[keep, None]], 1)
