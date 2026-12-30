# Copyright 2026 Kyosuke Inoue
# SPDX-License-Identifier: Apache-2.0
"""Pick COCO train2017 images with person and bird and write labels for train.py.

Usage: coco_subset.py instances_train2017.json IMAGE_DIR OUT_DIR
Takes every bird image, 12000 with only people and 4000 with neither, plus 600 more to
validate. Classes keep their COCO numbers, so training starts from the original class outputs.
"""
import collections
import json
import random
import sys
from pathlib import Path

PERSON, BIRD = 0, 14
CLASSES = {1: PERSON, 16: BIRD}  # COCO category id -> class number

ann, images, out = sys.argv[1], Path(sys.argv[2]).resolve(), Path(sys.argv[3]).resolve()
coco = json.load(open(ann))
info = {i["id"]: i for i in coco["images"]}
boxes, crowd = collections.defaultdict(list), set()
for a in coco["annotations"]:
    c = CLASSES.get(a["category_id"])
    if c is not None and a["iscrowd"]:
        crowd.add(a["image_id"])
    elif c is not None:
        boxes[a["image_id"]].append((c, a["bbox"]))
birds = sorted(i for i in boxes if any(c == BIRD for c, _ in boxes[i]))
known = set(birds) | crowd
people = sorted(i for i in boxes if i not in known)
others = sorted(i for i in info if i not in boxes and i not in crowd)
rng = random.Random(0)
for ids in (birds, people, others):
    rng.shuffle(ids)
split = {"val": birds[:200] + people[:350] + others[:50], "train": birds[200:] + people[350:12350] + others[50:4050]}
for name, ids in split.items():
    for kind in ("images", "labels"):
        (out / kind / name).mkdir(parents=True, exist_ok=True)
    for i in ids:
        w, h = info[i]["width"], info[i]["height"]
        lines = [
            f"{c} {(x + bw / 2) / w:.6f} {(y + bh / 2) / h:.6f} {bw / w:.6f} {bh / h:.6f}\n"
            for c, (x, y, bw, bh) in boxes.get(i, [])
            if bw > 1 and bh > 1
        ]
        (out / "labels" / name / f"{i:012d}.txt").write_text("".join(lines))
        link = out / "images" / name / f"{i:012d}.jpg"
        if not link.exists():
            link.symlink_to(images / info[i]["file_name"])
names = [c["name"] for c in sorted(coco["categories"], key=lambda c: c["id"])]
(out / "data.yaml").write_text(
    f"path: {out}\ntrain: images/train\nval: images/val\nnc: {len(names)}\nnames: {json.dumps(names)}\n"
)
print({k: len(v) for k, v in split.items()})
