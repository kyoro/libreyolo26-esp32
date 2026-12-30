# Update the ESP32-C6

English | [日本語](update-c6.ja.md)

The ESP32-P4 has no radio. WiFi runs on an ESP32-C6 with [ESP-Hosted](https://github.com/espressif/esp-hosted) firmware, which often ships in an old version. The webcam app then logs `major version mismatch`. It still worked for us, so **this update is optional**.

> [!CAUTION]
> - The old C6 firmware cannot be read back this way, so there is **no backup**.
> - Afterwards every P4 app needs `esp_hosted` **3.x**. Versions before 3 are not supported with 3.x firmware on the C6.
> - If the update goes wrong, you need a USB serial adapter on the UART pins of the C6 to recover.

This is what we did on one board whose firmware reported version 0.0.0. The P4 sends the new firmware over SDIO, using the official example of ESP-Hosted 3.1.0. Build `webcam/` once first, because that downloads the example. `PORT` is the serial port of the P4.

**1. Build the firmware for the C6.** The changes keep Bluetooth LE available, which the example turns off.

```bash
cp -R webcam/managed_components/espressif__esp_hosted/examples/ota/coprocessor_ota ~/c6-update
cd ~/c6-update/cp
```

In `main/idf_component.yml`, set the version of `espressif/esp_hosted` to `"3.1.0"`. In `sdkconfig.defaults` and `sdkconfig.defaults.esp32c6`, replace `CONFIG_BT_ENABLED=n` with `CONFIG_BT_ENABLED=y`. Then:

```bash
echo "CONFIG_BT_CONTROLLER_ONLY=y" >> sdkconfig.defaults
echo "CONFIG_ESP_HOSTED_CP_FEAT_BT=y" >> sdkconfig.defaults.esp32c6
idf.py set-target esp32c6 build
```

**2. Build the updater for the P4.** Set the same `esp_hosted` version in `../mcu_host/main/idf_component.yml`. In `../mcu_host/components/ota_partition/ota_partition.c`, change `CHUNK_SIZE` from 1500 to **1400**: 1500 is over the limit of the library, and the first write fails with `ESP_FAIL`.

```bash
cd ../mcu_host
echo "CONFIG_OTA_METHOD_PARTITION=y" >> sdkconfig.defaults
idf.py set-target esp32p4 build
```

**3. Run it.** This overwrites the app on the P4. Do not cut the power until it is done, about half a minute.

```bash
idf.py -p PORT -b 921600 flash
python -m esptool --chip esp32p4 -p PORT -b 921600 write_flash 0x5F0000 ../cp/build/eh_cp_ota_coprocessor_ota.bin
idf.py -p PORT monitor
```

The P4 restarts by itself and logs `host=3.1.0 coprocessor=3.1.0 (match)`. Messages such as `no response` before that are normal with old firmware.

**4. Flash `webcam/` again.**

Afterwards the board was on the network about 5 s after power-on instead of 7.5 s. We have not tested Bluetooth.
