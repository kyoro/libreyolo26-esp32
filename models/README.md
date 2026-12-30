# Models

LibreYOLO26n (object detection, 80 COCO classes) quantized for ESP-DL on the ESP32-P4.

| File | Input |
|:--|:--|
| `libreyolo26n_320_s8_p4.espdl` | 320 × 320 |
| `libreyolo26n_416_s8_p4.espdl` | 416 × 416 |
| `libreyolo26n_640_s8_p4.espdl` | 640 × 640 |
| `libreyolo26n_person_bird_320x256_s8_p4.espdl` | 320 × 256, only person and bird |
| `libreyolo26n_person_bird_256x192_s8_p4.espdl` | 256 × 192, only person and bird |

**Source:** [LibreYOLO/LibreYOLO26n](https://huggingface.co/LibreYOLO/LibreYOLO26n) by Xuban Ceccon, Copyright (c) 2026, [Apache-2.0](../LICENSE). These files are **modified versions**, also under Apache-2.0. They are not official LibreYOLO releases.

**Changes to the original weights**

1. The graph is cut after the six raw output convolutions. Box decoding, sigmoid and NMS run in [C++](../common/libreyolo26.cpp).
2. The first convolution is padded from 24 to 32 output channels with zeros. This does not change the float result.
3. ESP-PPQ quantizes the weights to INT8, with the six output layers in INT16, and tunes them for 100 steps (TQT).
4. Only `person_bird`: the weights were trained further, for 20 epochs on 19 000 images of COCO train2017 and then for 14 epochs on 29 600 images: 23 000 of COCO and 6600 of the [Open Images](https://storage.googleapis.com/openimages/web/index.html) training set, with other animals labeled too. The class outputs other than person and bird were removed. The COCO photos belong to their authors and have different licenses, some of them non-commercial. The Open Images photos are listed as CC BY 2.0 and their annotations are licensed by Google LLC under CC BY 4.0. No photos or annotations are included here.

**Calibration:** 128, 96 and 64 images of COCO val2017 for 320, 416 and 640 px, and 128 images of COCO train2017 for `person_bird`. The accuracy in the main README is measured on the other 4872 images.

**Input:** RGB in [0, 1], letterboxed to the center with gray (114).
**Output:** `box0`–`box2` hold left, top, right and bottom distances in cells for strides 8, 16 and 32. `score0`–`score2` hold 80 class logits, or 2 (person, bird).

To build them yourself, see [Rebuild the models](../README.md#rebuild-the-models).
