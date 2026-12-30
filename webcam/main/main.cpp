// Copyright 2026 Kyosuke Inoue
// SPDX-License-Identifier: Apache-2.0
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "webcam.hpp"

extern "C" void app_main(void)
{
    detector_start();
    camera_start();
    network_start();
    for (uint32_t last = 0;;) {
        vTaskDelay(pdMS_TO_TICKS(10000));
        const uint32_t now = g_camera_frames;
        ESP_LOGI("webcam", "camera %.1f fps, free SRAM %u KB (lowest %u), free PSRAM %u KB", (now - last) / 10.f,
                 (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
                 (unsigned)(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL) / 1024),
                 (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
        last = now;
    }
}
