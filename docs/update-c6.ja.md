# ESP32-C6 を更新する

[English](update-c6.md) | 日本語

ESP32-P4 には無線機能がなく、WiFi は [ESP-Hosted](https://github.com/espressif/esp-hosted) のファームウェアを入れた ESP32-C6 が受け持ちます。出荷時のファームが古いことが多く、その場合は webcam アプリのログに `major version mismatch` と出ます。そのままでも動いたので、**この更新は必須ではありません**。

> [!CAUTION]
> - この方法では元の C6 ファームを読み出せないため、**バックアップは取れません**。
> - 更新後は、P4 側のアプリすべてに `esp_hosted` **3.x** が必要です。3 より前の版は、3.x の C6 ファームとの組み合わせに対応していません。
> - 失敗した場合の復旧には、C6 の UART ピンにつなぐ USB シリアル変換器が必要です。

バージョン 0.0.0 と報告するファームが入ったボード 1 枚で行った手順です。ESP-Hosted 3.1.0 の公式サンプルを使い、P4 から SDIO 経由で新しいファームを送ります。サンプルのダウンロードを兼ねて、先に `webcam/` を一度ビルドしてください。`PORT` は P4 のシリアルポートです。

**1. C6 用のファームをビルドする。** サンプルでは無効になっている Bluetooth LE を残すための変更を加えます。

```bash
cp -R webcam/managed_components/espressif__esp_hosted/examples/ota/coprocessor_ota ~/c6-update
cd ~/c6-update/cp
```

`main/idf_component.yml` で `espressif/esp_hosted` のバージョンを `"3.1.0"` にします。`sdkconfig.defaults` と `sdkconfig.defaults.esp32c6` の `CONFIG_BT_ENABLED=n` を `CONFIG_BT_ENABLED=y` に変えます。続けて:

```bash
echo "CONFIG_BT_CONTROLLER_ONLY=y" >> sdkconfig.defaults
echo "CONFIG_ESP_HOSTED_CP_FEAT_BT=y" >> sdkconfig.defaults.esp32c6
idf.py set-target esp32c6 build
```

**2. P4 用の書き込みアプリをビルドする。** `../mcu_host/main/idf_component.yml` の `esp_hosted` も同じバージョンにします。`../mcu_host/components/ota_partition/ota_partition.c` の `CHUNK_SIZE` を 1500 から **1400** に変えます。1500 はライブラリの上限を超えるため、最初の書き込みが `ESP_FAIL` になります。

```bash
cd ../mcu_host
echo "CONFIG_OTA_METHOD_PARTITION=y" >> sdkconfig.defaults
idf.py set-target esp32p4 build
```

**3. 実行する。** P4 のアプリは上書きされます。終わるまで (30 秒ほど) 電源を切らないでください。

```bash
idf.py -p PORT -b 921600 flash
python -m esptool --chip esp32p4 -p PORT -b 921600 write_flash 0x5F0000 ../cp/build/eh_cp_ota_coprocessor_ota.bin
idf.py -p PORT monitor
```

P4 が自動で再起動し、`host=3.1.0 coprocessor=3.1.0 (match)` と出れば完了です。それまでに出る `no response` などは、古いファームでは正常です。

**4. `webcam/` を書き込み直す。**

更新後は、起動からネットワーク接続までが 7.5 秒から約 5 秒になりました。Bluetooth の動作は確認していません。
