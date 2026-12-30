// Copyright 2026 Kyosuke Inoue
// SPDX-License-Identifier: Apache-2.0
//
// The use of the UVC driver follows the basic_uvc_stream example of usb_host_uvc,
// Copyright Espressif Systems (Shanghai) CO LTD, Apache-2.0.
// USB camera (UVC, MJPEG) -> g_frame. Survives unplugging.
#include <cstdlib>
#include <cstring>
#include <vector>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "jpeg_dht.h"
#include "usb/usb_host.h"
#include "usb/uvc_host.h"
#include "webcam.hpp"

static const char *TAG = "camera";
static constexpr int WANT_W = 640, WANT_H = 480;

static SemaphoreHandle_t s_connected, s_gone;
static uvc_host_stream_format_t s_format;
static uint8_t s_addr;

Frame::Frame(uint32_t seq, size_t jpeg_size) :
    data((uint8_t *)heap_caps_malloc(HEADER + jpeg_size, MALLOC_CAP_SPIRAM)), size(HEADER + jpeg_size), seq(seq)
{
    if (data)
        memcpy(data, &seq, HEADER);
}
Frame::~Frame() { heap_caps_free(data); }

// Many cameras leave out the standard Huffman tables. The hardware decoder needs them.
static bool has_huffman_tables(const uint8_t *p, size_t n)
{
    for (size_t i = 2; i + 4 <= n && p[i] == 0xFF; i += 2 + (p[i + 2] << 8 | p[i + 3])) {
        if (p[i + 1] == 0xC4)
            return true;
        if (p[i + 1] == 0xDA)
            break;
    }
    return false;
}

static bool on_frame(const uvc_host_frame_t *f, void *)
{
    static uint32_t seq = 0;
    const uint8_t *p = f->data;
    const size_t n = f->data_len;
    if (n < 1000 || p[0] != 0xFF || p[1] != 0xD8)
        return true;
    const size_t extra = has_huffman_tables(p, n) ? 0 : sizeof(JPEG_DHT);
    auto frame = std::make_shared<Frame>(++seq, n + extra);
    if (!frame->data)
        return true;
    uint8_t *out = frame->data + Frame::HEADER;
    memcpy(out, p, 2);
    memcpy(out + 2, JPEG_DHT, extra);
    memcpy(out + 2 + extra, p + 2, n - 2);
    g_frame.set(std::move(frame));
    g_camera_frames++;
    return true; // copied, so the driver can have its buffer back
}

static void on_stream_event(const uvc_host_stream_event_data_t *e, void *)
{
    if (e->type == UVC_HOST_DEVICE_DISCONNECTED) {
        ESP_LOGW(TAG, "unplugged");
        g_camera_on = false;
        uvc_host_stream_close(e->device_disconnected.stream_hdl);
        xSemaphoreGive(s_gone);
    } else if (e->type == UVC_HOST_TRANSFER_ERROR) {
        ESP_LOGW(TAG, "USB transfer error %d", e->transfer_error.error);
    }
}

static void on_driver_event(const uvc_host_driver_event_data_t *e, void *)
{
    if (e->type != UVC_HOST_DRIVER_EVENT_DEVICE_CONNECTED || e->device_connected.uvc_stream_index != 0)
        return;
    size_t n = e->device_connected.frame_info_num;
    std::vector<uvc_host_frame_info_t> list(n);
    if (uvc_host_get_frame_list(e->device_connected.dev_addr, 0, (uvc_host_frame_info_t(*)[])list.data(), &n) != ESP_OK)
        return;
    // The MJPEG size closest to 640x480. The decoder writes rows in multiples of 16 pixels.
    int best = -1, best_distance = 0;
    for (size_t i = 0; i < n; i++) {
        const auto &f = list[i];
        ESP_LOGI(TAG, "offers format %d %ux%u %.0f fps", f.format, f.h_res, f.v_res, 1e7f / f.default_interval);
        const int d = abs((int)f.h_res - WANT_W) + abs((int)f.v_res - WANT_H);
        if (f.format == UVC_VS_FORMAT_MJPEG && f.h_res % 16 == 0 && f.h_res <= 1280 && (best < 0 || d < best_distance)) {
            best = i;
            best_distance = d;
        }
    }
    if (best < 0) {
        ESP_LOGE(TAG, "no usable MJPEG format");
        return;
    }
    s_addr = e->device_connected.dev_addr;
    s_format = {list[best].h_res, list[best].v_res, 0, UVC_VS_FORMAT_MJPEG};
    xSemaphoreGive(s_connected);
}

static void usb_task(void *)
{
    for (uint32_t flags;;) {
        usb_host_lib_handle_events(portMAX_DELAY, &flags);
        if (flags & USB_HOST_LIB_EVENT_FLAGS_NO_CLIENTS)
            usb_host_device_free_all();
    }
}

static void camera_task(void *)
{
    for (;;) {
        xSemaphoreTake(s_connected, portMAX_DELAY);
        xSemaphoreTake(s_gone, 0);
        uvc_host_stream_config_t cfg = {
            .event_cb = on_stream_event,
            .frame_cb = on_frame,
            .user_ctx = nullptr,
            .usb = {.dev_addr = s_addr, .vid = UVC_HOST_ANY_VID, .pid = UVC_HOST_ANY_PID, .uvc_stream_index = 0},
            .vs_format = s_format,
            .advanced = {.number_of_frame_buffers = 3,
                         .frame_size = 0,
                         .frame_heap_caps = MALLOC_CAP_SPIRAM,
                         .number_of_urbs = 3,
                         .urb_size = 10 * 1024,
                         .user_frame_buffers = nullptr},
        };
        uvc_host_stream_hdl_t stream = nullptr;
        esp_err_t err = uvc_host_stream_open(&cfg, pdMS_TO_TICKS(5000), &stream);
        if (err == ESP_OK)
            err = uvc_host_stream_start(stream);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "cannot start: %s", esp_err_to_name(err));
            if (stream)
                uvc_host_stream_close(stream);
            vTaskDelay(pdMS_TO_TICKS(2000));
            xSemaphoreGive(s_connected);
            continue;
        }
        ESP_LOGI(TAG, "streaming %ux%u MJPEG", s_format.h_res, s_format.v_res);
        g_camera_on = true;
        xSemaphoreTake(s_gone, portMAX_DELAY);
    }
}

void camera_start()
{
    s_connected = xSemaphoreCreateBinary();
    s_gone = xSemaphoreCreateBinary();
    usb_host_config_t host = {};
    host.intr_flags = ESP_INTR_FLAG_LOWMED;
    ESP_ERROR_CHECK(usb_host_install(&host));
    xTaskCreate(usb_task, "usb", 4096, nullptr, 15, nullptr);
    uvc_host_driver_config_t uvc = {};
    uvc.driver_task_stack_size = 6 * 1024;
    uvc.driver_task_priority = 16;
    uvc.xCoreID = tskNO_AFFINITY;
    uvc.create_background_task = true;
    uvc.event_cb = on_driver_event;
    ESP_ERROR_CHECK(uvc_host_install(&uvc));
    xTaskCreate(camera_task, "camera", 4096, nullptr, 10, nullptr);
}
