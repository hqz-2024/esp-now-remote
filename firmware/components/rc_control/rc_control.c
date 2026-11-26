#include "rc_control.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "app_config.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static const char *TAG = "rc_control";

static SemaphoreHandle_t s_lock;
static bool s_initialized;
static rc_control_snapshot_t s_state;
static int64_t s_last_telemetry_us;
static int64_t s_bind_until_us;
static int64_t s_last_input_us;

static int16_t clamp_i16(int32_t value, int16_t min, int16_t max)
{
    if (value < min) {
        return min;
    }
    if (value > max) {
        return max;
    }
    return (int16_t)value;
}

static void set_message(const char *message)
{
    snprintf(s_state.message, sizeof(s_state.message), "%s", message ? message : "");
}

static int16_t apply_trim(int16_t channel, int16_t trim)
{
    return clamp_i16((int32_t)channel + trim, -1000, 1000);
}

/* Integrate a centered throttle stick into a latched 0..1000 throttle value. */
static int16_t integrate_latched_throttle(int16_t current, int16_t stick_permille, int64_t dt_us)
{
    if (dt_us <= 0) {
        return current;
    }

    const int64_t max_dt_us = 100000LL;
    if (dt_us > max_dt_us) {
        dt_us = max_dt_us;
    }

    const int32_t delta = (int32_t)(
        (int64_t)stick_permille *
        RC_THROTTLE_INTEGRAL_PERMILLE_PER_SECOND *
        dt_us /
        1000000000LL);
    return clamp_i16((int32_t)current + delta, 0, 1000);
}

/* Translate the latest input snapshot into arm, trim and channel state. */
esp_err_t rc_control_handle_input(const rc_input_state_t *input)
{
    if (!s_initialized || input == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(20)) != pdTRUE) {
        return ESP_ERR_TIMEOUT;
    }

    const int64_t now = esp_timer_get_time();
    const int64_t input_dt_us = s_last_input_us > 0 ? now - s_last_input_us : 0;
    s_last_input_us = now;
    const bool link_was_ok = s_state.link_ok;
    s_state.link_ok = s_last_telemetry_us > 0 &&
                      (now - s_last_telemetry_us) < (int64_t)RC_LINK_HEALTH_TIMEOUT_MS * 1000LL;
    s_state.pca9554_ok = input->pca9554_ok;
    s_state.buttons = input->buttons;
    s_state.left_x = input->left_x;
    s_state.left_y = input->left_y;
    s_state.right_x = input->right_x;
    s_state.right_y = input->right_y;
    s_state.battery_mv = input->battery_mv;
    s_state.bind_requested = s_bind_until_us > now;

    if (!s_state.link_ok) {
        if (link_was_ok || s_state.armed) {
            s_state.throttle_permille = 0;
        }
        if (s_state.armed) {
            s_state.armed = false;
            set_message("LINK LOST");
        }
    }
    if (!s_state.pca9554_ok) {
        s_state.throttle_permille = 0;
        if (s_state.armed) {
            s_state.armed = false;
            set_message("BUTTON FAULT");
        }
    }

    if (s_state.pca9554_ok) {
        s_state.throttle_permille = integrate_latched_throttle(
            s_state.throttle_permille,
            input->left_y,
            input_dt_us);
    }

    if (input->short_events & RC_BUTTON_A) {
        if (!s_state.armed && s_state.link_ok &&
            s_state.receiver_status == RC_RX_STATUS_LINKED &&
            input->battery_mv >= 3300 &&
            s_state.throttle_permille <= RC_ARM_LOW_THROTTLE_PERMILLE) {
            s_state.armed = true;
            set_message("ARMED");
        } else if (s_state.armed) {
            s_state.armed = false;
            s_state.throttle_permille = 0;
            set_message("DISARMED");
        } else {
            set_message("THROTTLE/LINK");
        }
    }
    if (input->short_events & RC_BUTTON_B) {
        s_state.armed = false;
        s_state.throttle_permille = 0;
        set_message("KILL");
    }
    if (input->short_events & RC_BUTTON_C) {
        s_state.rate_high = !s_state.rate_high;
        set_message(s_state.rate_high ? "RATE HIGH" : "RATE LOW");
    }
    if (input->long_events & RC_BUTTON_C) {
        s_state.expo = !s_state.expo;
        set_message(s_state.expo ? "EXPO ON" : "EXPO OFF");
    }
    if (input->long_events & RC_BUTTON_B) {
        s_state.trim_mode = !s_state.trim_mode;
        set_message(s_state.trim_mode ? "TRIM MODE" : "TRIM DONE");
    }
    if (input->long_events & RC_BUTTON_A) {
        memset(s_state.trim, 0, sizeof(s_state.trim));
        set_message("TRIM RESET");
    }
    if ((input->short_events & RC_BUTTON_D) && s_state.trim_mode) {
        s_state.trim_axis = (uint8_t)((s_state.trim_axis + 1U) % 3U);
        set_message("NEXT TRIM");
    }
    if (input->bind_event & RC_BUTTON_D) {
        s_bind_until_us = now + (int64_t)RC_BIND_REQUEST_MS * 1000LL;
        s_state.bind_requested = true;
        set_message("BIND TX");
        ESP_LOGI(TAG, "bind request active for %u ms", RC_BIND_REQUEST_MS);
    }
    if ((input->short_events & RC_BUTTON_JOY1) && s_state.trim_mode) {
        s_state.trim[s_state.trim_axis] = 0;
        set_message("TRIM ZERO");
    }

    if (s_state.trim_mode) {
        const int16_t trim_value = (int16_t)((int32_t)input->right_x * 250 / 1000);
        s_state.trim[s_state.trim_axis] = trim_value;
        s_state.right_x = 0;
    }

    s_state.steering_permille = apply_trim(
        rc_protocol_shape_channel(input->left_x, s_state.rate_high, s_state.expo),
        s_state.trim[0]);
    s_state.servo1_permille = apply_trim(
        rc_protocol_shape_channel(input->right_y, s_state.rate_high, s_state.expo),
        s_state.trim[1]);
    s_state.servo2_permille = apply_trim(
        rc_protocol_shape_channel(s_state.right_x, s_state.rate_high, s_state.expo),
        s_state.trim[2]);

    xSemaphoreGive(s_lock);
    return ESP_OK;
}

esp_err_t rc_control_handle_telemetry(const rc_telemetry_frame_t *telemetry)
{
    if (!s_initialized || telemetry == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!rc_protocol_validate_telemetry(telemetry)) {
        return ESP_ERR_INVALID_CRC;
    }

    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(20)) != pdTRUE) {
        return ESP_ERR_TIMEOUT;
    }
    s_last_telemetry_us = esp_timer_get_time();
    s_state.link_ok = true;
    s_state.receiver_id = telemetry->receiver_id;
    s_state.receiver_battery_mv = telemetry->battery_mv;
    s_state.receiver_accepted_frames = telemetry->accepted_frames;
    s_state.receiver_dropped_frames = telemetry->dropped_frames;
    s_state.receiver_last_sequence = telemetry->last_control_sequence;
    s_state.rssi_dbm = telemetry->rssi_dbm;
    s_state.receiver_status = telemetry->status;
    if (telemetry->status == RC_RX_STATUS_LINKED &&
        (s_state.message[0] == '\0' ||
         strcmp(s_state.message, "WAIT RX") == 0 ||
         strcmp(s_state.message, "BIND TX") == 0)) {
        set_message("LINKED");
    }
    xSemaphoreGive(s_lock);
    return ESP_OK;
}

esp_err_t rc_control_build_frame(uint32_t device_id, rc_control_frame_t *frame)
{
    if (!s_initialized || frame == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(20)) != pdTRUE) {
        return ESP_ERR_TIMEOUT;
    }

    uint8_t flags = 0;
    if (s_state.armed) {
        flags |= RC_FLAG_ARMED;
    }
    if (s_state.bind_requested) {
        flags |= RC_FLAG_BIND_REQUEST;
    }
    if (s_state.rate_high) {
        flags |= RC_FLAG_RATE_HIGH;
    }
    if (s_state.expo) {
        flags |= RC_FLAG_EXPO;
    }
    if (s_state.trim_mode) {
        flags |= RC_FLAG_TRIM_MODE;
    }

    const esp_err_t err = rc_protocol_build_control(
        frame,
        device_id,
        s_state.tx_sequence++,
        (uint16_t)s_state.throttle_permille,
        s_state.steering_permille,
        s_state.servo1_permille,
        s_state.servo2_permille,
        s_state.buttons,
        flags,
        s_state.battery_mv);
    s_state.tx_frames++;
    xSemaphoreGive(s_lock);
    return err;
}

esp_err_t rc_control_get_snapshot(rc_control_snapshot_t *snapshot)
{
    if (!s_initialized || snapshot == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(20)) != pdTRUE) {
        return ESP_ERR_TIMEOUT;
    }
    *snapshot = s_state;
    snapshot->link_ok = s_last_telemetry_us > 0 &&
                        (esp_timer_get_time() - s_last_telemetry_us) <
                            (int64_t)RC_LINK_HEALTH_TIMEOUT_MS * 1000LL;
    if (!snapshot->link_ok && snapshot->armed) {
        snapshot->armed = false;
    }
    xSemaphoreGive(s_lock);
    return ESP_OK;
}

esp_err_t rc_control_init(void)
{
    if (s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    s_lock = xSemaphoreCreateMutex();
    if (s_lock == NULL) {
        return ESP_ERR_NO_MEM;
    }
    memset(&s_state, 0, sizeof(s_state));
    s_state.rate_high = false;
    s_state.expo = false;
    set_message("WAIT RX");
    s_initialized = true;
    ESP_LOGI(TAG, "remote control state initialized");
    return ESP_OK;
}
