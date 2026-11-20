#include "rc_link.h"

#include <inttypes.h>
#include <stddef.h>
#include <string.h>

#include "app_config.h"
#include "espidf_skills.h"
#include "esp_check.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_now.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static const char *TAG = "rc_link";
static const uint8_t s_broadcast_mac[ESP_NOW_ETH_ALEN] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

static bool s_initialized;
static uint8_t s_sta_mac[ESP_NOW_ETH_ALEN];
static uint32_t s_device_id;
static SemaphoreHandle_t s_peer_lock;
static rc_control_rx_callback_t s_control_callback;
static rc_telemetry_rx_callback_t s_telemetry_callback;

static esp_err_t rc_link_ensure_peer(const uint8_t mac[ESP_NOW_ETH_ALEN]);

/* Dispatch validated ESP-NOW payloads to the role-specific callback. */
static void rc_link_recv_callback(const esp_now_recv_info_t *info, const uint8_t *data, int data_len)
{
    if (info == NULL || data == NULL || info->src_addr == NULL) {
        return;
    }

    const esp_err_t peer_err = rc_link_ensure_peer(info->src_addr);
    if (peer_err != ESP_OK) {
        ESP_LOGD(TAG, "learn peer failed: %s", esp_err_to_name(peer_err));
    }

    const int8_t rssi = info->rx_ctrl != NULL ? (int8_t)info->rx_ctrl->rssi : 0;
    if (data_len == (int)sizeof(rc_control_frame_t) && s_control_callback != NULL) {
        rc_control_frame_t frame = {0};
        memcpy(&frame, data, sizeof(frame));
        if (rc_protocol_validate_control(&frame)) {
            s_control_callback(&frame, info->src_addr, rssi);
        }
    } else if (data_len == (int)sizeof(rc_telemetry_frame_t) && s_telemetry_callback != NULL) {
        rc_telemetry_frame_t frame = {0};
        memcpy(&frame, data, sizeof(frame));
        if (rc_protocol_validate_telemetry(&frame)) {
            s_telemetry_callback(&frame, info->src_addr, rssi);
        }
    }
}

/* Log ESP-NOW send completion for diagnostics. */
static void rc_link_send_callback(const esp_now_send_info_t *info, esp_now_send_status_t status)
{
    (void)info;
    if (status != ESP_NOW_SEND_SUCCESS) {
        ESP_LOGD(TAG, "esp-now send failed");
    }
}

/* Ensure a peer exists before sending a unicast telemetry frame. */
static esp_err_t rc_link_ensure_peer(const uint8_t mac[ESP_NOW_ETH_ALEN])
{
    if (mac == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    if (xSemaphoreTake(s_peer_lock, pdMS_TO_TICKS(100)) != pdTRUE) {
        return ESP_ERR_TIMEOUT;
    }

    esp_err_t err = ESP_OK;
    if (!esp_now_is_peer_exist(mac)) {
        esp_now_peer_info_t peer = {0};
        memcpy(peer.peer_addr, mac, ESP_NOW_ETH_ALEN);
        peer.channel = RC_WIFI_CHANNEL;
        peer.ifidx = WIFI_IF_STA;
        peer.encrypt = false;
        err = esp_now_add_peer(&peer);
        if (err == ESP_ERR_ESPNOW_EXIST) {
            err = ESP_OK;
        }
    }

    xSemaphoreGive(s_peer_lock);
    return err;
}

esp_err_t rc_link_init(
    rc_control_rx_callback_t control_callback,
    rc_telemetry_rx_callback_t telemetry_callback)
{
    if (s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    s_control_callback = control_callback;
    s_telemetry_callback = telemetry_callback;
    s_peer_lock = xSemaphoreCreateMutex();
    if (s_peer_lock == NULL) {
        return ESP_ERR_NO_MEM;
    }

    esp_err_t err = skills_event_loop_init();
    if (err != ESP_OK) {
        return err;
    }

    if (esp_netif_get_handle_from_ifkey("WIFI_STA_DEF") == NULL &&
        esp_netif_create_default_wifi_sta() == NULL) {
        return ESP_FAIL;
    }

    wifi_init_config_t init_cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_RETURN_ON_ERROR(esp_wifi_init(&init_cfg), TAG, "wifi init");
    ESP_RETURN_ON_ERROR(esp_wifi_set_storage(WIFI_STORAGE_RAM), TAG, "wifi storage");
    ESP_RETURN_ON_ERROR(esp_wifi_set_mode(WIFI_MODE_STA), TAG, "wifi mode");

    wifi_config_t sta_cfg = {0};
    sta_cfg.sta.threshold.authmode = WIFI_AUTH_OPEN;
    ESP_RETURN_ON_ERROR(esp_wifi_set_config(WIFI_IF_STA, &sta_cfg), TAG, "wifi config");
    ESP_RETURN_ON_ERROR(esp_wifi_start(), TAG, "wifi start");
    err = esp_wifi_set_ps(WIFI_PS_NONE);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "disable Wi-Fi power save failed: %s", esp_err_to_name(err));
    }
    ESP_RETURN_ON_ERROR(
        esp_wifi_set_protocol(WIFI_IF_STA, WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G | WIFI_PROTOCOL_11N | WIFI_PROTOCOL_LR),
        TAG,
        "set esp-now LR protocol");

    const wifi_country_t country = {
        .cc = "CN",
        .schan = 1,
        .nchan = 13,
        .max_tx_power = 20,
        .policy = WIFI_COUNTRY_POLICY_MANUAL,
    };
    err = esp_wifi_set_country(&country);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "set country failed: %s", esp_err_to_name(err));
    }
    ESP_RETURN_ON_ERROR(esp_wifi_set_bandwidth(WIFI_IF_STA, WIFI_BW_HT20), TAG, "wifi bandwidth");
    ESP_RETURN_ON_ERROR(esp_wifi_set_channel(RC_WIFI_CHANNEL, WIFI_SECOND_CHAN_NONE), TAG, "wifi channel");
    err = esp_wifi_set_max_tx_power(80);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "set max tx power failed: %s", esp_err_to_name(err));
    }

    ESP_RETURN_ON_ERROR(esp_now_init(), TAG, "esp-now init");
    ESP_RETURN_ON_ERROR(esp_now_register_recv_cb(rc_link_recv_callback), TAG, "rx callback");
    ESP_RETURN_ON_ERROR(esp_now_register_send_cb(rc_link_send_callback), TAG, "tx callback");

    esp_now_peer_info_t broadcast_peer = {0};
    memcpy(broadcast_peer.peer_addr, s_broadcast_mac, ESP_NOW_ETH_ALEN);
    broadcast_peer.channel = RC_WIFI_CHANNEL;
    broadcast_peer.ifidx = WIFI_IF_STA;
    broadcast_peer.encrypt = false;
    err = esp_now_add_peer(&broadcast_peer);
    if (err != ESP_OK && err != ESP_ERR_ESPNOW_EXIST) {
        return err;
    }

    ESP_RETURN_ON_ERROR(esp_wifi_get_mac(WIFI_IF_STA, s_sta_mac), TAG, "get MAC");
    s_device_id = ((uint32_t)s_sta_mac[2] << 24) |
                  ((uint32_t)s_sta_mac[3] << 16) |
                  ((uint32_t)s_sta_mac[4] << 8) |
                  (uint32_t)s_sta_mac[5];
    s_initialized = true;
    ESP_LOGI(
        TAG,
        "ESP-NOW LR ready, channel=%u, id=%08" PRIx32 ", mac=%02x:%02x:%02x:%02x:%02x:%02x",
        RC_WIFI_CHANNEL,
        s_device_id,
        s_sta_mac[0],
        s_sta_mac[1],
        s_sta_mac[2],
        s_sta_mac[3],
        s_sta_mac[4],
        s_sta_mac[5]);
    return ESP_OK;
}

esp_err_t rc_link_send_control(const rc_control_frame_t *frame)
{
    if (!s_initialized || frame == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    return esp_now_send(s_broadcast_mac, (const uint8_t *)frame, sizeof(*frame));
}

esp_err_t rc_link_send_telemetry(const uint8_t peer_mac[6], const rc_telemetry_frame_t *frame)
{
    if (!s_initialized || frame == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    const uint8_t *destination = s_broadcast_mac;
    esp_err_t err = ESP_OK;
    if (peer_mac != NULL) {
        err = rc_link_ensure_peer(peer_mac);
        if (err != ESP_OK) {
            return err;
        }
        destination = peer_mac;
    }

    return esp_now_send(destination, (const uint8_t *)frame, sizeof(*frame));
}

uint32_t rc_link_get_device_id(void)
{
    return s_device_id;
}
