// Copyright 2026 Kyosuke Inoue
// SPDX-License-Identifier: Apache-2.0
// WiFi through the ESP32-C6 on the board, and the web page.
//   /              page
//   /ws            WebSocket: binary = frame number + JPEG, text = detections
//   /snapshot.jpg  newest camera image
//   /detections    newest detections as JSON
#include <cstring>

#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mdns.h"
#include "nvs_flash.h"
#include "webcam.hpp"

static const char *TAG = "network";
extern const char index_html[] asm("_binary_index_html_start");
static constexpr int MAX_CLIENTS = 6;

static void on_net_event(void *netif, esp_event_base_t base, int32_t id, void *data)
{
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_CONNECTED) {
        // macOS waits 5 s for the IPv6 address of NAME.local if there is none.
        esp_netif_create_ip6_linklocal((esp_netif_t *)netif);
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        ESP_LOGW(TAG, "WiFi lost (reason %d), trying again", ((wifi_event_sta_disconnected_t *)data)->reason);
        vTaskDelay(pdMS_TO_TICKS(1000));
        esp_wifi_connect();
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ESP_LOGI(TAG, "open http://" IPSTR "/ or http://%s.local/", IP2STR(&((ip_event_got_ip_t *)data)->ip_info.ip),
                 CONFIG_WEBCAM_HOSTNAME);
    }
}

static esp_err_t get_page(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    return httpd_resp_sendstr(req, index_html);
}

static esp_err_t get_snapshot(httpd_req_t *req)
{
    FramePtr frame;
    uint32_t version = 0;
    if (!g_frame.get(frame, version))
        return httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "no camera image yet");
    httpd_resp_set_type(req, "image/jpeg");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, (const char *)frame->jpeg(), frame->jpeg_size());
}

static esp_err_t get_detections(httpd_req_t *req)
{
    std::string json = "{}";
    uint32_t version = 0;
    g_detections.get(json, version);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, json.data(), json.size());
}

static esp_err_t on_ws(httpd_req_t *req)
{
    if (req->method == HTTP_GET)
        return ESP_OK; // handshake done; sender_task finds the client by itself
    uint8_t buf[64];
    httpd_ws_frame_t in = {};
    in.payload = buf;
    return httpd_ws_recv_frame(req, &in, sizeof(buf)); // the page never sends anything
}

static void broadcast(httpd_handle_t server, httpd_ws_type_t type, const void *data, size_t size)
{
    int fds[MAX_CLIENTS];
    size_t n = MAX_CLIENTS;
    if (httpd_get_client_list(server, &n, fds) != ESP_OK)
        return;
    httpd_ws_frame_t out = {};
    out.type = type;
    out.payload = (uint8_t *)data;
    out.len = size;
    for (size_t i = 0; i < n; i++) {
        if (httpd_ws_get_fd_info(server, fds[i]) != HTTPD_WS_CLIENT_WEBSOCKET)
            continue;
        if (httpd_ws_send_frame_async(server, fds[i], &out) != ESP_OK)
            httpd_sess_trigger_close(server, fds[i]);
    }
}

// One task sends everything, so messages never mix on a socket. If the network is slow, it
// skips camera images instead of falling behind.
static void sender_task(void *server)
{
    FramePtr frame;
    std::string json;
    for (uint32_t frame_version = 0, json_version = 0;;) {
        bool idle = true;
        if (g_frame.get(frame, frame_version)) {
            broadcast(server, HTTPD_WS_TYPE_BINARY, frame->data, frame->size);
            frame.reset();
            idle = false;
        }
        if (g_detections.get(json, json_version)) {
            broadcast(server, HTTPD_WS_TYPE_TEXT, json.data(), json.size());
            idle = false;
        }
        if (idle)
            vTaskDelay(pdMS_TO_TICKS(5));
    }
}

void network_start()
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_t *netif = esp_netif_create_default_wifi_sta();
    esp_netif_set_hostname(netif, CONFIG_WEBCAM_HOSTNAME);
    const wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_net_event, netif));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_net_event, netif));
    if (!CONFIG_WEBCAM_WIFI_SSID[0])
        ESP_LOGE(TAG, "no WiFi name set, see webcam/sdkconfig.secrets.example");
    wifi_config_t wifi = {};
    strlcpy((char *)wifi.sta.ssid, CONFIG_WEBCAM_WIFI_SSID, sizeof(wifi.sta.ssid));
    strlcpy((char *)wifi.sta.password, CONFIG_WEBCAM_WIFI_PASSWORD, sizeof(wifi.sta.password));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi));
    ESP_ERROR_CHECK(esp_wifi_start());
    esp_wifi_set_ps(WIFI_PS_NONE);

    ESP_ERROR_CHECK(mdns_init());
    mdns_hostname_set(CONFIG_WEBCAM_HOSTNAME);
    mdns_service_add("LibreYOLO26 webcam", "_http", "_tcp", 80, nullptr, 0);

    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.stack_size = 8192;
    cfg.max_open_sockets = MAX_CLIENTS;
    cfg.lru_purge_enable = true;
    httpd_handle_t server;
    ESP_ERROR_CHECK(httpd_start(&server, &cfg));
    httpd_uri_t uris[] = {
        {.uri = "/", .method = HTTP_GET, .handler = get_page},
        {.uri = "/snapshot.jpg", .method = HTTP_GET, .handler = get_snapshot},
        {.uri = "/detections", .method = HTTP_GET, .handler = get_detections},
        {.uri = "/ws", .method = HTTP_GET, .handler = on_ws, .user_ctx = nullptr, .is_websocket = true},
    };
    for (auto &u : uris)
        ESP_ERROR_CHECK(httpd_register_uri_handler(server, &u));
    xTaskCreate(sender_task, "sender", 6144, server, 5, nullptr);
}
