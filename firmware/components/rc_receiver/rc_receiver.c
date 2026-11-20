#include "rc_receiver.h"

#include <string.h>

#include "app_config.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "nvs.h"

static const char *TAG = "rc_receiver";

static SemaphoreHandle_t s_lock;
static bool s_initialized;
static rc_receiver_snapshot_t s_state;
static int64_t s_boot_us;
static int64_t s_last_packet_us;
static bool s_has_previous_sequence;
static uint16_t s_telemetry_sequence;
static uint16_t s_valid_link_frames;
static bool s_bind_request_active;
static int64_t s_bind_until_us;

static int16_t clamp_permille(int16_t value)
{
    if (value < -1000) {
        return -1000;
    }
    if (value > 1000) {
        return 1000;
    }
    return value;
}

/* Persist the controller MAC and its 32-bit identifier. */
static esp_err_t save_peer(const uint8_t mac[6], uint32_t remote_id)
{
    nvs_handle_t nvs;
    ESP_RETURN_ON_ERROR(nvs_open(RC_NVS_NAMESPACE, NVS_READWRITE, &nvs), TAG, "open peer NVS");
    esp_err_t err = nvs_set_blob(nvs, RC_NVS_KEY_REMOTE_MAC, mac, 6);
    if (err == ESP_OK) {
        err = nvs_set_u32(nvs, RC_NVS_KEY_REMOTE_ID, remote_id);
    }
    if (err == ESP_OK) {
        err = nvs_commit(nvs);
    }
    nvs_close(nvs);
    return err;
}

/* Load a previously bound controller identity from NVS. */
static bool load_peer(uint8_t mac[6], uint32_t *remote_id)
{
    nvs_handle_t nvs;
    if (nvs_open(RC_NVS_NAMESPACE, NVS_READONLY, &nvs) != ESP_OK) {
        return false;
    }

    size_t length = 6;
    esp_err_t err = nvs_get_blob(nvs, RC_NVS_KEY_REMOTE_MAC, mac, &length);
    if (err == ESP_OK && length == 6 && remote_id != NULL) {
        err = nvs_get_u32(nvs, RC_NVS_KEY_REMOTE_ID, remote_id);
    }
    nvs_close(nvs);
    return err == ESP_OK;
}

/* Determine whether the receiver currently accepts a bind request. */
static bool bind_window_open(int64_t now)
{
    return !s_state.bound || (s_bind_until_us > 0 && now < s_bind_until_us);
}

/* Refresh timeout and bind-window state while holding the state mutex. */
static void refresh_locked(int64_t now)
{
    s_state.bind_window = bind_window_open(now);
    s_state.link_ok = s_state.bound && s_last_packet_us > 0 &&
                      (now - s_last_packet_us) < (int64_t)RC_FAILSAFE_TIMEOUT_MS * 1000LL;

    if (s_state.link_ok) {
        s_state.status = RC_RX_STATUS_LINKED;
    } else if (!s_state.bound && s_state.bind_window) {
        s_state.status = RC_RX_STATUS_BIND_WINDOW;
    } else if (s_state.bound) {
        s_state.status = RC_RX_STATUS_FAILSAFE;
    } else {
        s_state.status = RC_RX_STATUS_BOOT;
    }

    if (!s_state.link_ok) {
        s_state.armed = false;
        s_valid_link_frames = 0;
        s_has_previous_sequence = false;
    }
}

esp_err_t rc_receiver_init(void)
{
    if (s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    s_lock = xSemaphoreCreateMutex();
    if (s_lock == NULL) {
        return ESP_ERR_NO_MEM;
    }

    memset(&s_state, 0, sizeof(s_state));
    s_boot_us = esp_timer_get_time();
    s_state.status = RC_RX_STATUS_BOOT;
    s_state.bound = load_peer(s_state.peer_mac, &s_state.remote_id);
    s_state.bind_window = !s_state.bound;
    s_initialized = true;

    if (s_state.bound) {
        ESP_LOGI(
            TAG,
            "bound peer %02x:%02x:%02x:%02x:%02x:%02x id=%08lx; hold BOOT for re-pair",
            s_state.peer_mac[0],
            s_state.peer_mac[1],
            s_state.peer_mac[2],
            s_state.peer_mac[3],
            s_state.peer_mac[4],
            s_state.peer_mac[5],
            (unsigned long)s_state.remote_id);
    } else {
        ESP_LOGI(TAG, "no peer stored; bind requests remain open until pairing completes");
    }
    return ESP_OK;
}

esp_err_t rc_receiver_open_bind_window(uint32_t duration_ms)
{
    if (!s_initialized || duration_ms == 0) {
        return ESP_ERR_INVALID_ARG;
    }
    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(20)) != pdTRUE) {
        return ESP_ERR_TIMEOUT;
    }

    const int64_t now = esp_timer_get_time();
    s_bind_until_us = now + (int64_t)duration_ms * 1000LL;
    s_state.armed = false;
    s_last_packet_us = 0;
    s_valid_link_frames = 0;
    refresh_locked(now);
    xSemaphoreGive(s_lock);

    ESP_LOGI(TAG, "replacement pairing mode open for %u ms", duration_ms);
    return ESP_OK;
}

esp_err_t rc_receiver_handle_control(
    const rc_control_frame_t *frame,
    const uint8_t source_mac[6],
    int8_t rssi_dbm)
{
    if (!s_initialized || frame == NULL || source_mac == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!rc_protocol_validate_control(frame)) {
        return ESP_ERR_INVALID_CRC;
    }

    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(20)) != pdTRUE) {
        return ESP_ERR_TIMEOUT;
    }

    const int64_t now = esp_timer_get_time();
    const bool wants_bind = (frame->flags & RC_FLAG_BIND_REQUEST) != 0;
    const bool in_bind_window = bind_window_open(now);
    const bool first_bind_frame = wants_bind && !s_bind_request_active;
    s_bind_request_active = wants_bind;

    if (first_bind_frame) {
        ESP_LOGI(
            TAG,
            "bind request from %02x:%02x:%02x:%02x:%02x:%02x id=%08lx, window=%s",
            source_mac[0],
            source_mac[1],
            source_mac[2],
            source_mac[3],
            source_mac[4],
            source_mac[5],
            (unsigned long)frame->device_id,
            in_bind_window ? "open" : "closed");
    }

    if (wants_bind && in_bind_window) {
        memcpy(s_state.peer_mac, source_mac, 6);
        s_state.remote_id = frame->device_id;
        s_state.bound = true;
        s_bind_until_us = 0;
        s_has_previous_sequence = false;
        const esp_err_t save_err = save_peer(source_mac, frame->device_id);
        if (save_err != ESP_OK) {
            ESP_LOGE(TAG, "save peer failed: %s", esp_err_to_name(save_err));
        }
        ESP_LOGI(
            TAG,
            "bind accepted from %02x:%02x:%02x:%02x:%02x:%02x id=%08lx",
            source_mac[0],
            source_mac[1],
            source_mac[2],
            source_mac[3],
            source_mac[4],
            source_mac[5],
            (unsigned long)frame->device_id);
    } else if (wants_bind && first_bind_frame) {
        ESP_LOGW(TAG, "bind request rejected because replacement pairing is not open");
    }

    if (s_state.bind_window && !wants_bind) {
        xSemaphoreGive(s_lock);
        return ESP_ERR_NOT_ALLOWED;
    }

    if (!s_state.bound ||
        memcmp(source_mac, s_state.peer_mac, 6) != 0 ||
        frame->device_id != s_state.remote_id) {
        xSemaphoreGive(s_lock);
        return ESP_ERR_NOT_ALLOWED;
    }

    const bool link_was_alive = s_last_packet_us > 0 &&
                                (now - s_last_packet_us) < (int64_t)RC_FAILSAFE_TIMEOUT_MS * 1000LL;
    if (!link_was_alive) {
        s_has_previous_sequence = false;
    }

    if (!rc_protocol_sequence_is_newer(frame->sequence, s_state.last_sequence, s_has_previous_sequence)) {
        xSemaphoreGive(s_lock);
        return ESP_ERR_INVALID_STATE;
    }

    if (s_has_previous_sequence) {
        const uint16_t gap = (uint16_t)(frame->sequence - s_state.last_sequence);
        if (gap > 1 && gap < 1000) {
            s_state.dropped_frames = (uint16_t)(s_state.dropped_frames + gap - 1);
        }
    }

    s_has_previous_sequence = true;
    s_state.last_sequence = frame->sequence;
    s_state.accepted_frames++;
    s_last_packet_us = now;
    s_state.rssi_dbm = rssi_dbm;
    s_state.remote_buttons = frame->buttons;
    s_state.remote_flags = frame->flags;
    s_state.throttle_permille = frame->throttle_permille > 1000 ? 1000 : frame->throttle_permille;
    s_state.steering_permille = clamp_permille(frame->steering_permille);
    s_state.servo1_permille = clamp_permille(frame->servo1_permille);
    s_state.servo2_permille = clamp_permille(frame->servo2_permille);
    s_valid_link_frames++;

    if ((frame->buttons & RC_BUTTON_B) != 0) {
        s_state.armed = false;
    }
    if ((frame->flags & RC_FLAG_ARMED) == 0) {
        s_state.armed = false;
    } else if (!s_state.armed &&
               s_state.throttle_permille <= RC_ARM_LOW_THROTTLE_PERMILLE &&
               s_valid_link_frames >= RC_ARM_STABLE_FRAMES) {
        s_state.armed = true;
        ESP_LOGI(TAG, "motors armed");
    }

    refresh_locked(now);
    xSemaphoreGive(s_lock);
    return ESP_OK;
}

esp_err_t rc_receiver_refresh(void)
{
    if (!s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(10)) != pdTRUE) {
        return ESP_ERR_TIMEOUT;
    }
    refresh_locked(esp_timer_get_time());
    xSemaphoreGive(s_lock);
    return ESP_OK;
}

esp_err_t rc_receiver_build_telemetry(
    rc_telemetry_frame_t *telemetry,
    uint32_t receiver_id,
    uint16_t battery_mv)
{
    if (!s_initialized || telemetry == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(10)) != pdTRUE) {
        return ESP_ERR_TIMEOUT;
    }

    refresh_locked(esp_timer_get_time());
    const esp_err_t err = rc_protocol_build_telemetry(
        telemetry,
        receiver_id,
        s_telemetry_sequence++,
        s_state.last_sequence,
        s_state.accepted_frames,
        s_state.dropped_frames,
        battery_mv,
        s_state.rssi_dbm,
        s_state.status,
        s_state.link_ok ? 0x0001U : 0x0000U);
    xSemaphoreGive(s_lock);
    return err;
}

esp_err_t rc_receiver_get_snapshot(rc_receiver_snapshot_t *snapshot)
{
    if (!s_initialized || snapshot == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(10)) != pdTRUE) {
        return ESP_ERR_TIMEOUT;
    }
    refresh_locked(esp_timer_get_time());
    *snapshot = s_state;
    xSemaphoreGive(s_lock);
    return ESP_OK;
}

bool rc_receiver_get_peer_mac(uint8_t peer_mac[6])
{
    if (!s_initialized || peer_mac == NULL) {
        return false;
    }
    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(10)) != pdTRUE) {
        return false;
    }
    const bool bound = s_state.bound;
    if (bound) {
        memcpy(peer_mac, s_state.peer_mac, 6);
    }
    xSemaphoreGive(s_lock);
    return bound;
}
