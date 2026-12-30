// Copyright 2026 Kyosuke Inoue
// SPDX-License-Identifier: Apache-2.0
// g_frame -> hardware JPEG decoder -> LibreYOLO26n -> g_detections
#include "driver/jpeg_decode.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "libreyolo26.hpp"
#include "webcam.hpp"

static const char *TAG = "detector";

#if CONFIG_WEBCAM_MODEL_PERSON_BIRD || CONFIG_WEBCAM_MODEL_PERSON_BIRD_FAST
// The COCO number of each model output, which is what the web page expects.
static const int CLASSES[] = {0, 14};
#define COCO_CLASS(c) CLASSES[c]
#else
#define COCO_CLASS(c) (c)
#endif

static void detector_task(void *arg)
{
    auto *model = (dl::Model *)arg;
    dl::image::ImagePreprocessor pre(model, {0, 0, 0}, {255, 255, 255});
    pre.enable_letterbox({114, 114, 114});
    LibreYOLO26PostProcessor post(model, &pre, 0.25f, 0.7f, 50);

    jpeg_decoder_handle_t decoder;
    const jpeg_decode_engine_cfg_t engine = {.intr_priority = 0, .timeout_ms = 200};
    ESP_ERROR_CHECK(jpeg_new_decoder_engine(&engine, &decoder));
    const jpeg_decode_cfg_t to_rgb = {.output_format = JPEG_DECODE_OUT_FORMAT_RGB888,
                                      .rgb_order = JPEG_DEC_RGB_ELEMENT_ORDER_RGB,
                                      .conv_std = JPEG_YUV_RGB_CONV_STD_BT601};
    uint8_t *rgb = nullptr;
    size_t rgb_size = 0;

    FramePtr frame;
    int64_t last = esp_timer_get_time(), logged = last;
    float fps = 0;
    for (uint32_t version = 0, errors = 0;;) {
        if (!g_frame.get(frame, version)) {
            vTaskDelay(pdMS_TO_TICKS(5));
            continue;
        }
        const int64_t t0 = esp_timer_get_time();
        jpeg_decode_picture_info_t info;
        esp_err_t err = jpeg_decoder_get_info(frame->jpeg(), frame->jpeg_size(), &info);
        if (err == ESP_OK) {
            const size_t need = ((info.width + 15) & ~15) * ((info.height + 15) & ~15) * 3;
            if (need > rgb_size) {
                free(rgb);
                const jpeg_decode_memory_alloc_cfg_t out = {.buffer_direction = JPEG_DEC_ALLOC_OUTPUT_BUFFER};
                rgb = (uint8_t *)jpeg_alloc_decoder_mem(need, &out, &rgb_size);
                assert(rgb);
            }
            uint32_t written;
            err = jpeg_decoder_process(decoder, &to_rgb, frame->jpeg(), frame->jpeg_size(), rgb, rgb_size, &written);
        }
        if (err != ESP_OK) { // a damaged frame now and then is normal for USB cameras
            if (++errors % 50 == 1)
                ESP_LOGW(TAG, "%u frames not decoded (%s)", (unsigned)errors, esp_err_to_name(err));
            continue;
        }
        const int64_t t1 = esp_timer_get_time();
        const dl::image::img_t img = {
            .data = rgb, .width = (uint16_t)info.width, .height = (uint16_t)info.height, .pix_type = dl::image::DL_IMAGE_PIX_TYPE_RGB888};
        preprocess_average(pre, img);
        const int64_t t2 = esp_timer_get_time();
        model->run(dl::RUNTIME_MODE_MULTI_CORE);
        const int64_t t3 = esp_timer_get_time();
        post.clear_result();
        post.postprocess();
        const int64_t t4 = esp_timer_get_time();

        fps = 0.8f * fps + 0.2f * 1e6f / (t4 - last);
        last = t4;
        char buf[160];
        snprintf(buf, sizeof(buf),
                 "{\"seq\":%u,\"w\":%u,\"h\":%u,\"fps\":%.2f,\"ms\":{\"decode\":%.1f,\"pre\":%.1f,\"model\":%.1f,\"post\":%.1f},\"det\":[",
                 (unsigned)frame->seq, (unsigned)info.width, (unsigned)info.height, fps, (t1 - t0) / 1e3f, (t2 - t1) / 1e3f, (t3 - t2) / 1e3f,
                 (t4 - t3) / 1e3f);
        std::string json = buf;
        for (const auto &r : post.get_result(info.width, info.height)) {
            snprintf(buf, sizeof(buf), "%s[%d,%.3f,%d,%d,%d,%d]", json.back() == '[' ? "" : ",", COCO_CLASS(r.category), r.score,
                     r.box[0], r.box[1], r.box[2], r.box[3]);
            json += buf;
        }
        g_detections.set(json + "]}");
        if (t4 - logged > 10'000'000) {
            logged = t4;
            ESP_LOGI(TAG, "%.1f detections/s: decode %.1f, pre %.1f, model %.1f, post %.1f ms", fps, (t1 - t0) / 1e3f, (t2 - t1) / 1e3f,
                     (t3 - t2) / 1e3f, (t4 - t3) / 1e3f);
        }
        frame.reset();
    }
}

void detector_start()
{
    // Everything in PSRAM: USB and WiFi need the fast SRAM, which would only save about 14 ms here.
    auto *model = new dl::Model("model", fbs::MODEL_LOCATION_IN_FLASH_PARTITION);
    model->minimize();
    // Lowest priority: camera and network interrupt it on both cores.
    xTaskCreatePinnedToCore(detector_task, "detector", 12 * 1024, model, 1, nullptr, 1);
}
