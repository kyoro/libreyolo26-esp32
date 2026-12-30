<div align="center">

<img src="assets/thumbnail.jpg" alt="ESP32-P4 で動く LibreYOLO26。USB カメラの映像から物体を検出し、ブラウザに表示" width="100%">

# libreyolo26-esp32

**[LibreYOLO26](https://github.com/LibreYOLO/libreyolo26) を ESP32-P4 だけで動かし、USB カメラの映像と検出結果をブラウザに表示します。**

[![License](https://img.shields.io/badge/license-Apache--2.0-0891b2)](LICENSE)
![ESP-IDF](https://img.shields.io/badge/ESP--IDF-v5.5.7-e7352c)
![Target](https://img.shields.io/badge/target-ESP32--P4-333)

[English](README.md) | 日本語

</div>

ESP32-P4 のボードに USB カメラをつないで Web ページを開くと、ライブ映像に COCO 80 クラスの検出枠が重なって表示されます。検出はチップ上で行い、クラウドも PC も使いません。

最新の YOLO をマイコンに移植する実装例として、エクスポート、量子化、C++ の後処理、USB カメラ、WiFi、Web ページまでをまとめています。

> [!NOTE]
> **非公式**の移植です。LibreYOLO、Espressif、Ultralytics とは提携しておらず、承認も受けていません。モデルは [Xuban Ceccon 氏と LibreYOLO プロジェクト](https://github.com/LibreYOLO) の成果です。気に入ったら、まず源流にスターと支援をお願いします。

## 結果

ESP32-P4 rev v3.2 (400 MHz、PSRAM 32 MB 250 MHz、Flash 16 MB) で、[`benchmark/`](benchmark) を使って 2026-12-30 に実測しました。

| 入力 | 前処理 | 推論 1コア | 推論 2コア | 後処理 | 合計 2コア | PSRAM | mAP 50-95 float → INT8 |
|--:|--:|--:|--:|--:|--:|--:|--:|
| 320 | 5.1 ms | 378 ms | 280 ms | 3.7 ms | **289 ms** (3.5 fps) | 4.5 MB | 32.1 → 30.1 |
| 416 | 7.8 ms | 672 ms | 508 ms | 6.2 ms | **522 ms** (1.9 fps) | 5.2 MB | 36.4 → 33.5 |
| 640 | 12.7 ms | 1684 ms | 1304 ms | 14.3 ms | **1331 ms** (0.75 fps) | 8.2 MB | 41.7 → 37.2 |

- モデルは各 3.8 MB です。ベンチマークはほかに内蔵 SRAM を約 164 KB 使います。JPEG デコードの時間は含みません。
- mAP は、COCO val2017 のうち較正に使っていない 4872 枚での値です。INT8 の値は実機ではなく、PC 上の ESP-PPQ シミュレーションによるものです。実機の出力がシミュレーションと一致することは、3 サイズともテスト入力 1 件で確認しました (出力は INT16 で、±1 LSB まで許容)。

![ESP32-P4 上で 320、416、640 px で検出した結果](results/detections.jpg)

<sub>枠は実機の計算結果です。写真: LibreYOLO26 のメンテナー、Apache-2.0。冒頭の画像は、320 px の結果を使ったイメージ図です。</sub>

**USB カメラと Web ページ** (`webcam/`、640 × 480 MJPEG、約 29 fps):

| モデル | 検出 | JPEG デコード / 前処理 / 推論 / 後処理 |
|:--|--:|--:|
| COCO 80 クラス、320 × 320 | 約 2.5 回/秒 | 4 / 33 / 約 350 / 4 ms |
| 人と鳥、320 × 256 | 約 3.1 回/秒 | 4 / 33 / 約 290 / 0.3 ms |
| 人と鳥、256 × 192 | 約 5.4 回/秒 | 4 / 25 / 約 160 / 0.1 ms |

推論がベンチマークより遅いのは、USB と WiFi が CPU と PSRAM を分け合うためです。この値はシリアルログのものです。以前の版では、ブラウザ 1 台に約 20 fps の映像が届きました (ネットワークの状態によって変わります)。

## クラスを絞る

**人と鳥**だけを検出するモデルも入れてあります。使うには、`webcam/` で `idf.py menuconfig` を実行し、*LibreYOLO26 webcam → Model* で選んで書き込みます。入力の縦横比をカメラ画像に近づけて、余白の計算を減らしています。

| モデル (INT8) | 検出 | 人 AP50 | 鳥 AP50 | しきい値 40% での人: 発見率 / 誤検出 |
|:--|--:|--:|--:|--:|
| 80 クラス、320 × 320 | 2.5 回/秒 | 62.3 | 36.1 | 40% / 14 件 |
| **人と鳥、320 × 256** | 3.1 回/秒 | **64.7** | **41.5** | **48%** / 24 件 |
| 人と鳥、256 × 192 | **5.4 回/秒** | 61.1 | 33.6 | 47% / 23 件 |

カメラと同じ 640 × 480 の COCO val2017 の画像 217 枚で測りました。鳥の画像は少ないので、鳥の値は目安です。

**学習データには、ほかの動物も必要でした。** 最初の版は人と鳥だけを学習したため、リスを鳥と間違えました。そこで、リスなどの哺乳類と鳥の写真を加えて学習し直しました。しきい値 40% での結果です。

| モデル (INT8) | 動物の写真で鳥と誤検出 | 写真で見つけた鳥 | 動画: 見つけた鳥 / 誤検出 |
|:--|--:|--:|--:|
| 80 クラス、320 × 320 | 404 枚中 25 枚 | 449 羽中 302 羽 | 30 羽中 9 羽 / 12 件 |
| 最初の版、320 × 256 | 404 枚中 92 枚 | 449 羽中 328 羽 | 30 羽中 19 羽 / 27 件 |
| **人と鳥、320 × 256** | **404 枚中 5 枚** | **449 羽中 330 羽** | 30 羽中 18 羽 / 4 件 |
| 人と鳥、256 × 192 | **404 枚中 5 枚** | 449 羽中 316 羽 | 30 羽中 13 羽 / **0 件** |

写真は、Open Images の検証・テスト用データにあるリス、ほかの小さな哺乳類、鳥です。動画は、鳥、シマリス、リスが映る画面をボードのカメラで撮った 44 フレームで、正解は私たちが付けました。どちらも学習には使っていません。ぶれたり一部が隠れたりしたシマリスは、今も鳥と間違えることがあります。

## 必要なもの

- チップリビジョン 3.1 以降の **ESP32-P4** ボード (PSRAM 32 MB、Flash 16 MB、USB ホスト端子つき)
- WiFi 用にボードに載った **ESP32-C6**。SDIO の配線が ESP32-P4-Function-EV-Board と同じもの (CLK 18、CMD 19、D0–D3 14–17、RESET 54)。ほかのピンは `menuconfig` で設定できます。
- MJPEG に対応した **USB カメラ** (UVC)。ほとんどの製品が対応しています。
- [ESP-IDF v5.5.7](https://docs.espressif.com/projects/esp-idf/en/v5.5.7/esp32p4/get-started/)

動作を確認したのは、ボード 1 枚とカメラ 1 台です。

## はじめかた

量子化済みのモデルが入っているので、必要なのは ESP-IDF だけです。

```bash
git clone https://github.com/kyoro/libreyolo26-esp32.git
cd libreyolo26-esp32/webcam
cp sdkconfig.secrets.example sdkconfig.secrets   # WiFi の名前とパスワードを書く
idf.py -p PORT -b 921600 flash monitor
```

ログに出るアドレス (`http://<IP>/` か `http://libreyolo.local/`) を、同じネットワークから開きます。

- `sdkconfig.secrets` を後から変えたときは、`webcam/sdkconfig` を消してからビルドしてください。
- ログに `major version mismatch` と出たら、ESP32-C6 のファームが古い状態です。手元ではそのままでも動きました。詳しくは [ESP32-C6 を更新する](docs/update-c6.ja.md) をどうぞ。

> [!WARNING]
> ページに**パスワードはありません**。同じネットワークの人は誰でも映像を見られます。ビルドした `.bin` には WiFi のパスワードが入るので、人に渡さないでください。

カメラなしで速度を測る場合:

```bash
cd benchmark
idf.py -p PORT -b 921600 flash monitor
```

## しくみ

```mermaid
flowchart LR
    cam[USB カメラ] -- MJPEG --> p4[ESP32-P4<br>USB ホスト]
    p4 --> jpg[ハードウェア<br>JPEG デコーダ] --> yolo[LibreYOLO26n INT8<br>ESP-DL、2 コア] --> nms[枠の復元と NMS]
    p4 -- JPEG のまま --> ws[WebSocket]
    nms -- 枠を JSON で --> ws
    ws -- ESP32-C6 経由の WiFi --> web[ブラウザが<br>映像と枠を描画]
```

カメラの JPEG はそのままブラウザに送り、枠はブラウザが描くので、チップ上での再エンコードはありません。常に最新のフレームだけを扱うため、検出や回線が遅いときは遅延がたまらず、フレームを飛ばします。

| パス | 内容 |
|:--|:--|
| [`webcam/`](webcam) | USB カメラ → 検出 → Web ページ |
| [`benchmark/`](benchmark) | 320、416、640 px の速度とメモリ |
| [`common/`](common) | ESP-DL 用の LibreYOLO26 後処理 |
| [`models/`](models) | 量子化済みモデル |
| [`tools/`](tools) | エクスポート、量子化、評価 |
| [`docs/`](docs) | WiFi チップの更新手順 |

Web サーバーには `/snapshot.jpg` (最新の画像) と `/detections` (最新の結果、JSON) もあります。

## 移植で効いた工夫

ほかのモデルを移植するときの参考にどうぞ。

1. **生の出力でグラフを切る。** 枠の復元、sigmoid、NMS は C++ なら軽く、INT8 には向きません。LibreYOLO26 には NMS が必要です。
2. **最初の層を 24 から 32 チャネルにゼロで広げる。** ESP-DL は出力 16 チャネル単位で計算し、端数が遅くなります。float の結果は変わらず、320 px でこの層が 107 ms から 40 ms になりました。
3. **出力 6 層を INT16 にして調整する (TQT)。** 320 px、500 枚での mAP は、単純な INT8 が 31.1、この方法が 33.6、float が 35.5 でした。
4. **内蔵 SRAM を 128 KB モデルに貸す。** 320 px で約 14 ms 速くなります。webcam アプリでは USB と WiFi がこのメモリを必要とするため、使っていません。
5. **FreeRTOS を 1000 Hz にする。** 既定の 100 Hz では `pdMS_TO_TICKS(5)` が 0 になります。ポーリングするタスクがコアを 1 つ占有し、検出が 0.9 回/秒まで落ちました。
6. **画像は画素を平均して縮小する。** ESP-DL は出力 1 画素につき元の 1 画素だけを拾います。平均すると約 20 ms 余分にかかりますが、人と鳥のモデルの mAP が 23.9 から 25.0 に上がりました。
7. **TCP の送信バッファを小さくする。** 64 KB では映像が最大 1.6 秒止まりました。23 KB にして再送の待ち時間も短くすると、0.3 秒に収まりました。

## モデルを作り直す

ONNX のバージョンが違うため、Python 3.12 の環境を 2 つ用意します。`CALIB.txt` と `EVAL.txt` には、COCO の画像パスを 1 行に 1 つ書きます。

```bash
# 環境 1: tools/requirements-export.txt
python tools/export_onnx.py OUT_DIR 320 416 640

# 環境 2: tools/requirements-quantize.txt
python tools/quantize.py OUT_DIR/n_320.onnx models/libreyolo26n_320_s8_p4.espdl CALIB.txt 320 --int16 heads --tqt 100
python tools/evaluate.py models/libreyolo26n_320_s8_p4.native 320 EVAL.txt instances_val2017.json
```

較正に使った画像は、320 px が 128 枚、416 px が 96 枚 (`--n 96`)、640 px が 64 枚 (`--n 64`) です。`--test-values` を付けるとモデルに照合用データが入り、ベンチマークが実機とシミュレーションを比べます。ファイルが大きくなるので `benchmark/partitions_verify.csv` を使ってください。

## 自分のクラスで学習する

人と鳥のモデルはこの手順で作りました。2 つのモデルは同じ重みで、小さいほうはサイズを 192x256 にします。2 回の学習にかかった時間は、Apple M5 Pro で 48 分と 65 分です。ほかの動物は学習に使うだけで、書き出すモデルからは出力を取り除きます。ほかのクラスにするときは、[`coco_subset.py`](tools/coco_subset.py) と [`animal_subset.py`](tools/animal_subset.py) の画像の選び方、`--classes`、[`detector.cpp`](webcam/main/detector.cpp) の一覧を書き換えてください。

```bash
# 環境 1
python tools/coco_subset.py instances_train2017.json train2017/ DATASET
python tools/train.py DATASET/data.yaml 256 20 person_bird
python tools/animal_subset.py instances_train2017.json train2017/ OPEN_IMAGES_DIR DATASET
python tools/train.py DATASET/data.yaml 320 14 with_animals runs/person_bird/weights/best.pt
python tools/export_onnx.py OUT_DIR 256x320 --weights runs/with_animals/weights/best.pt --classes 0,14 --name person_bird

# 環境 2
python tools/quantize.py OUT_DIR/person_bird_256x320.onnx models/libreyolo26n_person_bird_320x256_s8_p4.espdl CALIB.txt 256x320 --int16 heads --tqt 100
python tools/evaluate.py models/libreyolo26n_person_bird_320x256_s8_p4.native 256x320 EVAL.txt instances_val2017.json --classes 0,14
```

ツールに渡すサイズは「高さx幅」です。

## 確認していないこと

ほかのボードとカメラ、動作中のカメラの抜き差し、複数人での同時表示、長時間の連続動作、LibreYOLO26 の大きいモデルと検出以外のタスク。

## 謝辞

このプロジェクトは、多くの方の成果の上に薄い層を重ねたものです。心から感謝します。

- **[LibreYOLO26](https://github.com/LibreYOLO/libreyolo26)** の **Xuban Ceccon** 氏: コードも重みも本当に自由に使える最新の YOLO と、デモ写真に。[LibreYOLO を支援する](https://opencollective.com/libreyolo)こともできます。
- **[LibreYOLO](https://github.com/LibreYOLO/libreyolo)** と貢献者の皆さん: エクスポートに使ったライブラリに。
- LibreYOLO26 が土台にした成果: [PaddleClas](https://github.com/PaddlePaddle/PaddleClas) (HGNetv2)、[timm](https://github.com/huggingface/pytorch-image-models)、[D-FINE](https://github.com/Peterande/D-FINE)、[MMDetection](https://github.com/open-mmlab/mmdetection)、[MMRotate](https://github.com/open-mmlab/mmrotate)、[MMPose](https://github.com/open-mmlab/mmpose)、[Muon](https://github.com/KellerJordan/Muon)、[TensorFlow TPU models](https://github.com/tensorflow/tpu)、そして [YOLOX](https://arxiv.org/abs/2107.08430) と [YOLOv10](https://arxiv.org/abs/2405.14458) のアイデア
- **[Espressif](https://github.com/espressif)**: [ESP-DL](https://github.com/espressif/esp-dl)、[ESP-PPQ](https://github.com/espressif/esp-ppq)、[ESP-IDF](https://github.com/espressif/esp-idf)、[USB UVC ドライバ](https://github.com/espressif/esp-usb)、[ESP-Hosted](https://github.com/espressif/esp-hosted) に。
- OpenPPL の **[PPQ](https://github.com/OpenPPL/ppq)**: ESP-PPQ の元になったツールです。
- **[COCO](https://cocodataset.org)**: 学習、較正、評価に使ったデータに。
- **[Open Images](https://storage.googleapis.com/openimages/web/index.html)** (Google と撮影者のみなさん): リスなどの動物と鳥の写真に。
- **[ONNX](https://github.com/onnx/onnx)**、[onnxsim](https://github.com/daquexian/onnx-simplifier)、[ONNX Runtime](https://github.com/microsoft/onnxruntime)

モデルを研究などに使う場合は、LibreYOLO26 を引用してください。

```bibtex
@software{libreyolo26,
  title  = {LibreYOLO26},
  author = {Ceccon, Xuban},
  year   = {2026},
  doi    = {10.5281/zenodo.25725781},
  url    = {https://github.com/LibreYOLO/libreyolo26}
}
```

## ライセンス

LibreYOLO26 と同じ [Apache-2.0](LICENSE) です。再配布するときは [NOTICE](NOTICE) も残してください。重みと写真の出どころ、変更した点、MIT License の部分をまとめています。

ビルド時には次のコンポーネントがダウンロードされます。このリポジトリには含まれませんが、ビルドしたファームウェアには含まれます。

| コンポーネント | ライセンス |
|:--|:--|
| ESP-DL、dl_fft | MIT |
| esp_new_jpeg | Espressif MIT (Espressif 製品での利用に限る) |
| usb、usb_host_uvc、esp_hosted、esp_wifi_remote、wifi_remote_over_eppp、eppp_link、esp_serial_slave_link、mdns | Apache-2.0 |
| ESP-IDF | Apache-2.0 ([一部は別のライセンス](https://docs.espressif.com/projects/esp-idf/en/v5.5.7/esp32p4/COPYRIGHT.html)) |

COCO と Open Images の画像は含みません。製品名は各権利者のもので、対応関係を示すためにだけ使っています。
