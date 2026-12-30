// Copyright 2026 Kyosuke Inoue
// SPDX-License-Identifier: Apache-2.0
// Speed and memory of LibreYOLO26n at 320, 416 and 640 px on one embedded photo.
#include "dl_image_jpeg.hpp"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_partition.h"
#include "esp_timer.h"
#include "libreyolo26.hpp"

extern const uint8_t jpg_start[] asm("_binary_demo_jpg_start");
extern const uint8_t jpg_end[] asm("_binary_demo_jpg_end");
static const char *TAG = "ly26";

// Fast SRAM lent to the model's tensors. 256 does not fit and crashes.
static constexpr int internal_kb = 128;

static float ms_since(int64_t t0) { return (esp_timer_get_time() - t0) / 1000.f; }

static float time_run(dl::Model &model, dl::runtime_mode_t mode, int n = 5)
{
    int64_t t0 = esp_timer_get_time();
    for (int i = 0; i < n; i++) model.run(mode);
    return ms_since(t0) / n;
}

static void bench(const char *partition, const dl::image::img_t &img)
{
    if (!esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, partition))
        return;
    const size_t psram0 = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    const size_t sram0 = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    int64_t t0 = esp_timer_get_time();
    dl::Model model(partition, fbs::MODEL_LOCATION_IN_FLASH_PARTITION, internal_kb * 1024); // weights copied to PSRAM
    const float load = ms_since(t0);

    // Bit-exact comparison with the ESP-PPQ simulation, using the vectors stored in the model.
    fbs::FbsModel *fbs = model.get_fbs_model();
    fbs->load_map();
    dl::TensorBase *vector = fbs->get_test_input_tensor(model.get_inputs().begin()->first);
    fbs->clear_map();
    const char *verdict = !vector ? "SKIPPED(no vectors in model)" : model.test() == ESP_OK ? "PASS" : "FAIL";
    delete vector;
    printf("RESULT %s selftest=%s\n", partition, verdict);
    model.profile_module(true);
    model.minimize();
    printf("RESULT %s internal_kb=%d load_ms=%.0f psram_kb=%u sram_kb=%u\n", partition, internal_kb, load,
           (unsigned)((psram0 - heap_caps_get_free_size(MALLOC_CAP_SPIRAM)) / 1024),
           (unsigned)((sram0 - heap_caps_get_free_size(MALLOC_CAP_INTERNAL)) / 1024));

    dl::image::ImagePreprocessor pre(&model, {0, 0, 0}, {255, 255, 255});
    pre.enable_letterbox({114, 114, 114});
    LibreYOLO26PostProcessor post(&model, &pre, 0.25f, 0.7f, 100);

    pre.preprocess(img);
    const float single = time_run(model, dl::RUNTIME_MODE_SINGLE_CORE);
    pre.preprocess(img);
    const float dual = time_run(model, dl::RUNTIME_MODE_MULTI_CORE);

    t0 = esp_timer_get_time();
    pre.preprocess(img);
    const float t_pre = ms_since(t0);
    model.run(dl::RUNTIME_MODE_MULTI_CORE);
    t0 = esp_timer_get_time();
    post.clear_result();
    post.postprocess();
    const float t_post = ms_since(t0);

    printf("RESULT %s pre_ms=%.1f single_ms=%.1f dual_ms=%.1f post_ms=%.1f\n", partition, t_pre, single, dual, t_post);
    for (const auto &r : post.get_result(img.width, img.height))
        printf("DET %s cls=%d score=%.3f box=%d,%d,%d,%d\n", partition, r.category, r.score, r.box[0], r.box[1],
               r.box[2], r.box[3]);
}

extern "C" void app_main(void)
{
    ESP_LOGI(TAG, "PSRAM %u KB free, SRAM %u KB free", (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024),
             (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024));
    dl::image::jpeg_img_t jpg = {.data = (void *)jpg_start, .data_len = (size_t)(jpg_end - jpg_start)};
    auto img = dl::image::sw_decode_jpeg(jpg, dl::image::DL_IMAGE_PIX_TYPE_RGB888);
    printf("RESULT image %dx%d\n", img.width, img.height);
    for (const char *p : {"m320", "m416", "m640"}) bench(p, img);
    heap_caps_free(img.data);
    printf("DONE\n");
}
