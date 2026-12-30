<div align="center">

<img src="assets/thumbnail.jpg" alt="LibreYOLO26 on ESP32-P4: object detection from a USB camera, shown in the browser" width="100%">

# libreyolo26-esp32

**[LibreYOLO26](https://github.com/LibreYOLO/libreyolo26) running entirely on an ESP32-P4, with a USB camera and a live web page.**

[![License](https://img.shields.io/badge/license-Apache--2.0-0891b2)](LICENSE)
![ESP-IDF](https://img.shields.io/badge/ESP--IDF-v5.5.7-e7352c)
![Target](https://img.shields.io/badge/target-ESP32--P4-333)

English | [日本語](README.ja.md)

</div>

Plug a USB webcam into an ESP32-P4 board and open a web page: you see the live video with boxes around the 80 COCO object classes. Detection runs on the chip. No cloud and no PC are involved.

This repository is a worked example of porting a modern YOLO to a microcontroller: export, quantization, C++ postprocessing, USB camera, WiFi and web page.

> [!NOTE]
> This is an **unofficial** community port. It is not affiliated with or endorsed by LibreYOLO, Espressif or Ultralytics. The model is the work of [Xuban Ceccon and the LibreYOLO project](https://github.com/LibreYOLO). If you like it, star and support them first.

## Results

Measured on 2026-12-30 with [`benchmark/`](benchmark) on an ESP32-P4 rev v3.2 at 400 MHz, with 32 MB PSRAM at 250 MHz and 16 MB flash.

| Input | Pre | Inference, 1 core | Inference, 2 cores | Post | Total, 2 cores | PSRAM | mAP 50-95, float → INT8 |
|--:|--:|--:|--:|--:|--:|--:|--:|
| 320 | 5.1 ms | 378 ms | 280 ms | 3.7 ms | **289 ms** (3.5 fps) | 4.5 MB | 32.1 → 30.1 |
| 416 | 7.8 ms | 672 ms | 508 ms | 6.2 ms | **522 ms** (1.9 fps) | 5.2 MB | 36.4 → 33.5 |
| 640 | 12.7 ms | 1684 ms | 1304 ms | 14.3 ms | **1331 ms** (0.75 fps) | 8.2 MB | 41.7 → 37.2 |

- Each model file is 3.8 MB. The benchmark also uses about 164 KB of internal SRAM. JPEG decoding is not included.
- mAP is on the 4872 images of COCO val2017 that were not used for calibration. The INT8 numbers come from the ESP-PPQ simulation on a PC, not from the board. For all three sizes, the board gave the same output as the simulation on one test input (within ±1 LSB, the outputs are INT16).

![Detections computed on the ESP32-P4 at 320, 416 and 640 px](results/detections.jpg)

<sub>Boxes computed on the board. Photo: LibreYOLO26 maintainer, Apache-2.0. The picture at the top is an illustration that uses the 320 px result.</sub>

**USB camera and web page** (`webcam/`, 320 px model, 640 × 480 MJPEG, one browser):

| | |
|:--|--:|
| Camera | about 29 fps |
| Video in the browser | about 20 fps |
| Detection | about 2.7 per second |
| JPEG decode / pre / inference / post | 4 / 5 / about 350 / 4 ms |

Inference is slower than in the benchmark because USB and WiFi share the CPU and the PSRAM. The browser and detection figures were taken before the ESP32-C6 firmware was [updated](docs/update-c6.md) and depend on your network.

## What you need

- An **ESP32-P4** board, chip revision 3.1 or newer, with 32 MB PSRAM, 16 MB flash and a USB host port
- An **ESP32-C6** on the board for WiFi, wired over SDIO like the ESP32-P4-Function-EV-Board (CLK 18, CMD 19, D0–D3 14–17, RESET 54). Other pins can be set in `menuconfig`.
- A **USB webcam** that offers MJPEG (UVC). Almost all do.
- [ESP-IDF v5.5.7](https://docs.espressif.com/projects/esp-idf/en/v5.5.7/esp32p4/get-started/)

It has been tested on one board with one camera.

## Quick start

The quantized models are included, so you only need ESP-IDF.

```bash
git clone https://github.com/kyoro/libreyolo26-esp32.git
cd libreyolo26-esp32/webcam
cp sdkconfig.secrets.example sdkconfig.secrets   # then enter your WiFi name and password
idf.py -p PORT -b 921600 flash monitor
```

Open the address in the log, `http://<IP>/` or `http://libreyolo.local/`, from the same network.

- If you change `sdkconfig.secrets` later, delete `webcam/sdkconfig` before you build again.
- If the log says `major version mismatch`, the ESP32-C6 has old firmware. It worked anyway for us. See [Update the ESP32-C6](docs/update-c6.md).

> [!WARNING]
> The page has **no password**: everyone on your network can watch the camera. The built `.bin` contains your WiFi password, so do not share it.

To measure speed without a camera:

```bash
cd benchmark
idf.py -p PORT -b 921600 flash monitor
```

## How it works

```mermaid
flowchart LR
    cam[USB camera] -- MJPEG --> p4[ESP32-P4<br>USB host]
    p4 --> jpg[Hardware<br>JPEG decoder] --> yolo[LibreYOLO26n INT8<br>ESP-DL, 2 cores] --> nms[Box decoding<br>and NMS]
    p4 -- JPEG frames --> ws[WebSocket]
    nms -- boxes as JSON --> ws
    ws -- WiFi via ESP32-C6 --> web[Browser draws<br>video and boxes]
```

The camera's JPEG frames go to the browser unchanged and the browser draws the boxes, so nothing is encoded on the chip. The newest frame always wins: slow detection or a slow network skips frames instead of adding delay.

| Path | Contents |
|:--|:--|
| [`webcam/`](webcam) | USB camera → detection → web page |
| [`benchmark/`](benchmark) | Speed and memory at 320, 416 and 640 px |
| [`common/`](common) | LibreYOLO26 postprocessing for ESP-DL |
| [`models/`](models) | Quantized models |
| [`tools/`](tools) | Export, quantization and evaluation |
| [`docs/`](docs) | Updating the WiFi chip |

The web server also offers `/snapshot.jpg` (newest image) and `/detections` (newest result as JSON).

## Porting notes

What made the difference, in case you port another model:

1. **Cut the graph at the raw outputs.** Box decoding, sigmoid and NMS are cheap in C++ and bad for INT8. LibreYOLO26 needs NMS.
2. **Pad the first layer from 24 to 32 channels with zeros.** ESP-DL computes 16 output channels at a time and is slow on the rest. The float result is identical, and this layer went from 107 to 40 ms at 320 px.
3. **Quantize the six output layers to INT16 and tune (TQT).** At 320 px on 500 images, plain INT8 gave 31.1 mAP, this gave 33.6, and float gives 35.5.
4. **Lend 128 KB of internal SRAM to the model.** Saves about 14 ms at 320 px. The webcam app does without, because USB and WiFi need that memory.
5. **Run FreeRTOS at 1000 Hz.** At the default 100 Hz, `pdMS_TO_TICKS(5)` is 0. A polling task then took a whole core and detection fell to 0.9 per second.
6. **Keep the TCP send buffer small.** With 64 KB the video paused for up to 1.6 s. 23 KB and a shorter retransmission timeout brought that down to 0.3 s.

## Rebuild the models

Use two Python 3.12 environments, because the ONNX versions differ. `CALIB.txt` and `EVAL.txt` list one COCO image path per line.

```bash
# Environment 1: tools/requirements-export.txt
python tools/export_onnx.py OUT_DIR 320 416 640

# Environment 2: tools/requirements-quantize.txt
python tools/quantize.py OUT_DIR/n_320.onnx models/libreyolo26n_320_s8_p4.espdl CALIB.txt 320 --int16 heads --tqt 100
python tools/evaluate.py models/libreyolo26n_320_s8_p4.native 320 EVAL.txt instances_val2017.json
```

We calibrated with 128 images for 320 px, 96 for 416 (`--n 96`) and 64 for 640 (`--n 64`). With `--test-values` the model carries a test vector and the benchmark compares the board with the simulation. Such files are larger and need `benchmark/partitions_verify.csv`.

## Not tested

Other boards and cameras, unplugging the camera while running, several viewers at once, runs of many hours, and the larger models and other tasks of LibreYOLO26.

## Acknowledgements

This project is a small layer on top of other people's work. Thank you to:

- **[LibreYOLO26](https://github.com/LibreYOLO/libreyolo26)** by **Xuban Ceccon**, for a modern YOLO whose code *and* weights are truly open, and for the demo photo. You can [sponsor LibreYOLO](https://opencollective.com/libreyolo).
- **[LibreYOLO](https://github.com/LibreYOLO/libreyolo)** and its contributors, for the library we export with
- The work LibreYOLO26 itself builds on: [PaddleClas](https://github.com/PaddlePaddle/PaddleClas) (HGNetv2), [timm](https://github.com/huggingface/pytorch-image-models), [D-FINE](https://github.com/Peterande/D-FINE), [MMDetection](https://github.com/open-mmlab/mmdetection), [MMRotate](https://github.com/open-mmlab/mmrotate), [MMPose](https://github.com/open-mmlab/mmpose), [Muon](https://github.com/KellerJordan/Muon), [TensorFlow TPU models](https://github.com/tensorflow/tpu), and the ideas of [YOLOX](https://arxiv.org/abs/2107.08430) and [YOLOv10](https://arxiv.org/abs/2405.14458)
- **[Espressif](https://github.com/espressif)**, for [ESP-DL](https://github.com/espressif/esp-dl), [ESP-PPQ](https://github.com/espressif/esp-ppq), [ESP-IDF](https://github.com/espressif/esp-idf), the [USB UVC driver](https://github.com/espressif/esp-usb) and [ESP-Hosted](https://github.com/espressif/esp-hosted)
- **[PPQ](https://github.com/OpenPPL/ppq)** by OpenPPL, which ESP-PPQ is based on
- **[COCO](https://cocodataset.org)**, for the data used to calibrate and evaluate
- **[ONNX](https://github.com/onnx/onnx)**, [onnxsim](https://github.com/daquexian/onnx-simplifier) and [ONNX Runtime](https://github.com/microsoft/onnxruntime)

If you use the model in your work, please cite LibreYOLO26:

```bibtex
@software{libreyolo26,
  title  = {LibreYOLO26},
  author = {Ceccon, Xuban},
  year   = {2026},
  doi    = {10.5281/zenodo.25725781},
  url    = {https://github.com/LibreYOLO/libreyolo26}
}
```

## License

[Apache-2.0](LICENSE), the same license as LibreYOLO26. Please keep [NOTICE](NOTICE) when you redistribute: it lists the origin of the weights and the photo, what was changed, and the parts under the MIT License.

The build downloads these components. They are not in this repository, and firmware you build contains them:

| Component | License |
|:--|:--|
| ESP-DL, dl_fft | MIT |
| esp_new_jpeg | Espressif MIT (for use on Espressif products only) |
| usb, usb_host_uvc, esp_hosted, esp_wifi_remote, wifi_remote_over_eppp, eppp_link, esp_serial_slave_link, mdns | Apache-2.0 |
| ESP-IDF | Apache-2.0, with [other licenses for some parts](https://docs.espressif.com/projects/esp-idf/en/v5.5.7/esp32p4/COPYRIGHT.html) |

COCO images are not included. Product names belong to their owners and are used only to say what this project works with.
