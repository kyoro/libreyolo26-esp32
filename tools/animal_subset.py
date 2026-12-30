# Copyright 2026 Kyosuke Inoue
# SPDX-License-Identifier: Apache-2.0
"""Add other animals to the output of coco_subset.py, so that they are not taken for birds.

Usage: animal_subset.py instances_train2017.json IMAGE_DIR OPEN_IMAGES_DIR DATASET

1. Labels the COCO animals (cat to giraffe) in the pictures DATASET already has.
2. Adds up to 400 more COCO pictures of each of them, and 900 of bears.
3. Adds Open Images pictures of squirrels, other small mammals and more birds, scaled to 640 px.
   COCO has no class for small mammals. They are labeled as bear, which is what the original
   weights tend to call them.
4. Leaves out Open Images pictures where LibreYOLO26l finds a person or bird without a label.

OPEN_IMAGES_DIR needs class-descriptions-boxable.csv and oidv6-train-annotations-bbox.csv from
https://storage.googleapis.com/openimages/web/download_v7.html
"""
import collections
import csv
import http.client
import io
import json
import random
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

from PIL import Image

PERSON, BIRD, BEAR = 0, 14, 21
ANIMALS = range(15, 24)
PEOPLE = ["Person", "Man", "Woman", "Boy", "Girl"]
BIRDS = [
    "Bird", "Duck", "Goose", "Swan", "Owl", "Eagle", "Falcon", "Parrot", "Raven", "Woodpecker",
    "Blue jay", "Sparrow", "Magpie", "Chicken", "Turkey", "Penguin", "Ostrich", "Canary",
]
BIG = {"Cat": 15, "Dog": 16, "Horse": 17, "Sheep": 18, "Cattle": 19, "Elephant": 20, "Bear": 21, "Zebra": 22, "Giraffe": 23}
MAMMALS = {
    "Squirrel": 1810, "Rabbit": 700, "Raccoon": 310, "Fox": 400, "Skunk": 39,
    "Hamster": 150, "Mouse": 150, "Hedgehog": 100, "Otter": 200, "Red panda": 100,
}  # how many pictures to take
MORE_BIRDS = {"Blue jay": 350, "Sparrow": 350, "Woodpecker": 350, "Magpie": 350, "Raven": 350, "Canary": 350, "Bird": 1600}

rng = random.Random(0)


def add_coco(ann, images, out):
    coco = json.load(open(ann))
    number = {c["id"]: i for i, c in enumerate(sorted(coco["categories"], key=lambda c: c["id"]))}
    info = {i["id"]: i for i in coco["images"]}
    boxes, crowd = collections.defaultdict(list), set()
    for a in coco["annotations"]:
        c = number[a["category_id"]]
        if c == PERSON or c == BIRD or c in ANIMALS:
            if a["iscrowd"]:
                crowd.add(a["image_id"])
            else:
                boxes[a["image_id"]].append((c, a["bbox"]))
    have = [(p.parent.name, int(p.stem)) for p in out.glob("labels/*/0*.txt")]
    used = {i for _, i in have} | crowd
    for c in ANIMALS:
        ids = sorted(i for i in boxes if i not in used and any(k == c for k, _ in boxes[i]))
        rng.shuffle(ids)
        ids = ids[: 900 if c == BEAR else 400]
        used |= set(ids)
        have += [("train", i) for i in ids]
    for split, i in have:
        w, h = info[i]["width"], info[i]["height"]
        (out / "labels" / split / f"{i:012d}.txt").write_text("".join(
            f"{c} {(x + bw / 2) / w:.6f} {(y + bh / 2) / h:.6f} {bw / w:.6f} {bh / h:.6f}\n"
            for c, (x, y, bw, bh) in boxes.get(i, []) if bw > 1 and bh > 1
        ))
        link = out / "images" / split / f"{i:012d}.jpg"
        if not link.exists():
            link.symlink_to(images / info[i]["file_name"])


def choose_open_images(folder):
    mid = {name: m for m, name in csv.reader(open(folder / "class-descriptions-boxable.csv"))}
    number = {mid[n]: PERSON for n in PEOPLE} | {mid[n]: BIRD for n in BIRDS}
    number |= {mid[n]: BEAR for n in MAMMALS} | {mid[n]: c for n, c in BIG.items()}
    boxes, skip = collections.defaultdict(list), set()
    with open(folder / "oidv6-train-annotations-bbox.csv") as f:
        next(f)
        for line in f:
            v = line.split(",", 13)
            if v[2] in number:
                if v[10] == "1" or v[11] == "1":  # one box around a group, or a drawing
                    skip.add(v[0])
                else:
                    boxes[v[0]].append((number[v[2]], v[2], *map(float, v[4:8])))
    picked = {}
    for name, n in [*MAMMALS.items(), *MORE_BIRDS.items()]:
        ids = sorted(i for i, b in boxes.items() if i not in skip and i not in picked and any(x[1] == mid[name] for x in b))
        rng.shuffle(ids)
        picked |= {i: boxes[i] for i in ids[:n]}
    return picked


def download(i, path):
    for attempt in range(4):
        try:
            c = http.client.HTTPSConnection("open-images-dataset.s3.amazonaws.com", timeout=20)
            c.request("GET", f"/train/{i}.jpg")
            r = c.getresponse()
            data = r.read()
            if r.status != 200:
                raise OSError(f"HTTP {r.status}")
            img = Image.open(io.BytesIO(data)).convert("RGB")
            img.thumbnail((640, 640), Image.LANCZOS)
            img.save(path, "JPEG", quality=92)
            return
        except (OSError, http.client.HTTPException):
            time.sleep(attempt + 1)
    print("could not download", i)


def iou(a, b):
    w, h = min(a[2], b[2]) - max(a[0], b[0]), min(a[3], b[3]) - max(a[1], b[1])
    both = max(w, 0) * max(h, 0)
    return both / ((a[2] - a[0]) * (a[3] - a[1]) + (b[2] - b[0]) * (b[3] - b[1]) - both + 1e-9)


def add_open_images(folder, out):
    from libreyolo import LibreYOLO

    picked = choose_open_images(folder)
    path = {i: out / "images" / "train" / f"oi_{i}.jpg" for i in picked}
    with ThreadPoolExecutor(64) as pool:
        list(pool.map(lambda i: path[i].exists() or download(i, path[i]), picked))
    model, kept = LibreYOLO("LibreYOLO26l.pt"), 0
    for i, boxes in picked.items():
        if not path[i].exists():
            continue
        w, h = Image.open(path[i]).size
        known = [(c, (x0 * w, y0 * h, x1 * w, y1 * h)) for c, _, x0, x1, y0, y1 in boxes]
        found = model.predict(str(path[i]), conf=0.4, imgsz=640)
        found = (found[0] if isinstance(found, list) else found).boxes
        missing = any(
            (c == PERSON and max((iou(b, k) for n, k in known if n == PERSON), default=0) < 0.3)
            or (c == BIRD and max((iou(b, k) for _, k in known), default=0) < 0.3)
            for c, b in zip(found.cls.tolist(), found.xyxy.tolist())
        )
        if missing:
            path[i].unlink()
            continue
        kept += 1
        (out / "labels" / "train" / f"oi_{i}.txt").write_text("".join(
            f"{c} {(x0 + x1) / 2:.6f} {(y0 + y1) / 2:.6f} {x1 - x0:.6f} {y1 - y0:.6f}\n" for c, _, x0, x1, y0, y1 in boxes
        ))
    print("Open Images pictures:", kept)


if __name__ == "__main__":
    ann, images, folder, out = sys.argv[1], *(Path(p).resolve() for p in sys.argv[2:5])
    add_coco(ann, images, out)
    add_open_images(folder, out)
    print("training pictures:", len(list(out.glob("labels/train/*.txt"))))
