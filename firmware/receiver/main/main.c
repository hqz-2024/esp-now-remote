#include <stdbool.h>
#include <stdint.h>

#include "app_config.h"
#include "driver/gpio.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "espidf_skills.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "rc_battery.h"
#include "rc_link.h"
#include "rc_motor.h"
#include "rc_protocol.h"
#include "rc_receiver.h"
#include "rc_servo.h"
#include "rc_status_led.h"

static const char *TAG = "receiver_main";
static uint32_t s_receiver_id;
static float s_slewed_throttle;
static int64_t s_last_control_log_us;
static int64_t s_last_reject_log_us;
static uint32_t s_rejected_controls;
static esp_err_t s_last_reject_error;

/* Receive and validate controller packets in the ESP-NOW callback. */
static void on_control(
    const rc_control_frame_t *frame,
    const uint8_t source_mac[6],
    int8_t rssi_dbm)
{
    const esp_err_t err = rc_receiver_handle_control(frame, source_mac, rssi_dbm);
    const int64_t now = esp_timer_get_time();
    if (err == ESP_OK) {
        if (s_last_control_log_us == 0 || (now - s_last_control_log_us) >= 1000000LL) {
            ESP_LOGI(
                TAG,
                "control rx seq=%u rssi=%d dBm buttons=0x%02x flags=0x%02x throttle=%u",
                frame->sequence,
                rssi_dbm,
                frame->buttons,
                frame->flags,
                frame->throttle_permille);
            s_last_control_log_us = now;
        }
        s_rejected_controls = 0;
        return;
    }

    if (err == ESP_ERR_NOT_ALLOWED ||
        err == ESP_ERR_INVALID_STATE ||
        err == ESP_ERR_INVALID_CRC) {
        s_rejected_controls++;
        s_last_reject_error = err;
        if (s_last_reject_log_us == 0 || (now - s_last_reject_log_us) >= 1000000LL) {
            ESP_LOGW(
                TAG,
                "control rejected: count=%lu last=%s",
                (unsigned long)s_rejected_controls,
                esp_err_to_name(s_last_reject_error));
            s_last_reject_log_us = now;
            s_rejected_controls = 0;
        }
    } else {
        ESP_LOGE(TAG, "control handling failed: %s", esp_err_to_name(err));
    }
}

/* Produce safe, slew-limited motor and servo outputs at 50 Hz. */
static void output_task(void *arg)
{
    (void)arg;
    TickType_t last_wake = xTaskGetTickCount();

    while (true) {
        rc_receiver_snapshot_t state;
        if (rc_receiver_get_snapshot(&state) != ESP_OK) {
            rc_motor_stop();
            rc_servo_center();
            s_slewed_throttle = 0.0f;
            vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(RC_OUTPUT_INTERVAL_MS));
            continue;
        }

        const float requested = state.armed && state.link_ok
                                    ? (float)state.throttle_permille / 1000.0f
                                    : 0.0f;
        if (requested < s_slewed_throttle || !state.armed || !state.link_ok) {
            s_slewed_throttle = requested;
        } else if (requested > s_slewed_throttle) {
            s_slewed_throttle += RC_THROTTLE_SLEW_PER_20MS;
            if (s_slewed_throttle > requested) {
                s_slewed_throttle = requested;
            }
        }

        const float turn = ((float)state.steering_permille / 1000.0f) * RC_TURN_MIX_GAIN;
        float left = s_slewed_throttle * (1.0f + turn);
        float right = s_slewed_throttle * (1.0f - turn);
        if (left < 0.0f) {
            left = 0.0f;
        } else if (left > 1.0f) {
            left = 1.0f;
        }
        if (right < 0.0f) {
            right = 0.0f;
        } else if (right > 1.0f) {
            right = 1.0f;
        }
        esp_err_t output_err = rc_motor_set_normalized(left, right);
        if (output_err != ESP_OK) {
            rc_motor_stop();
            ESP_LOGE(TAG, "motor output failed: %s", esp_err_to_name(output_err));
        }

        if (state.link_ok) {
            const int servo1 = (int)RC_SERVO_CENTER_US +
                               ((int)state.servo1_permille * (int)RC_SERVO_TRAVEL_US / 1000);
            const int servo2 = (int)RC_SERVO_CENTER_US +
                               ((int)state.servo2_permille * (int)RC_SERVO_TRAVEL_US / 1000);
            output_err = rc_servo_set_us((unsigned)servo1, (unsigned)servo2);
        } else {
            output_err = rc_servo_center();
        }
        if (output_err != ESP_OK) {
            ESP_LOGE(TAG, "servo output failed: %s", esp_err_to_name(output_err));
        }

        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(RC_OUTPUT_INTERVAL_MS));
    }
}

/* Send receiver voltage, RSSI and counters to the controller at 5 Hz. */
static void telemetry_task(void *arg)
{
    (void)arg;
    TickType_t last_wake = xTaskGetTickCount();
    while (true) {
        uint16_t battery_mv = 0;
        rc_battery_read_mv(&battery_mv);

        rc_telemetry_frame_t telemetry;
        if (rc_receiver_build_telemetry(&telemetry, s_receiver_id, battery_mv) == ESP_OK) {
            uint8_t peer_mac[6];
            const uint8_t *destination = rc_receiver_get_peer_mac(peer_mac) ? peer_mac : NULL;
            const esp_err_t err = rc_link_send_telemetry(destination, &telemetry);
            if (err != ESP_OK) {
                ESP_LOGD(TAG, "telemetry send failed: %s", esp_err_to_name(err));
            }
        }
        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(RC_TELEMETRY_INTERVAL_MS));
    }
}

/* Drive the single RGB status LED according to bind/link/armed state. */
static void led_task(void *arg)
{
    (void)arg;
    bool blink = false;
    bool have_previous = false;
    bool previous_bound = false;
    bool previous_link = false;
    bool previous_armed = false;
    bool previous_bind_window = false;
    int64_t last_snapshot_error_us = 0;
    int64_t last_led_error_us = 0;
    TickType_t last_wake = xTaskGetTickCount();

    while (true) {
        rc_receiver_snapshot_t state;
        const esp_err_t snapshot_err = rc_receiver_get_snapshot(&state);
        if (snapshot_err != ESP_OK) {
            const int64_t now = esp_timer_get_time();
            if (last_snapshot_error_us == 0 || (now - last_snapshot_error_us) >= 1000000LL) {
                ESP_LOGW(TAG, "receiver state unavailable: %s", esp_err_to_name(snapshot_err));
                last_snapshot_error_us = now;
            }
            vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(100));
            continue;
        }

        if (!have_previous ||
            previous_bound != state.bound ||
            previous_link != state.link_ok ||
            previous_armed != state.armed ||
            previous_bind_window != state.bind_window) {
            ESP_LOGI(
                TAG,
                "state bound=%d link=%d armed=%d pairing=%d rssi=%d dBm accepted=%u dropped=%u",
                state.bound,
                state.link_ok,
                state.armed,
                state.bind_window,
                state.rssi_dbm,
                state.accepted_frames,
                state.dropped_frames);
            have_previous = true;
            previous_bound = state.bound;
            previous_link = state.link_ok;
            previous_armed = state.armed;
            previous_bind_window = state.bind_window;
        }
        blink = !blink;

        esp_err_t led_err;
        if (state.bind_window) {
            led_err = rc_status_led_set(0, 0, blink ? 40 : 0);
        } else if (!state.link_ok) {
            led_err = rc_status_led_set(40, 0, 0);
        } else if (state.armed) {
            led_err = rc_status_led_set(0, 30, 0);
        } else {
            led_err = rc_status_led_set(30, 12, 0);
        }
        if (led_err != ESP_OK) {
            const int64_t now = esp_timer_get_time();
            if (last_led_error_us == 0 || (now - last_led_error_us) >= 1000000LL) {
                ESP_LOGE(TAG, "status LED update failed: %s", esp_err_to_name(led_err));
                last_led_error_us = now;
            }
        }

        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(100));
    }
}

/* Enter the 30-second replacement-pairing mode after a two-second BOOT hold. */
static void bind_button_task(void *arg)
{
    (void)arg;
    bool raw_pressed = false;
    bool stable_pressed = false;
    bool long_fired = false;
    int64_t raw_changed_us = esp_timer_get_time();
    int64_t pressed_us = 0;
    TickType_t last_wake = xTaskGetTickCount();

    while (true) {
        const int64_t now = esp_timer_get_time();
        const bool pressed = gpio_get_level(RC_RX_BOOT_GPIO) == 0;
        if (pressed != raw_pressed) {
            raw_pressed = pressed;
            raw_changed_us = now;
        }

        if ((now - raw_changed_us) >= (int64_t)RC_BIND_BUTTON_DEBOUNCE_MS * 1000LL &&
            stable_pressed != raw_pressed) {
            stable_pressed = raw_pressed;
            if (stable_pressed) {
                pressed_us = now;
                long_fired = false;
                ESP_LOGI(TAG, "BOOT button pressed");
            } else {
                ESP_LOGI(TAG, "BOOT button released");
            }
        }

        if (stable_pressed && !long_fired &&
            (now - pressed_us) >= (int64_t)RC_BIND_BUTTON_LONG_MS * 1000LL) {
            long_fired = true;
            const esp_err_t err = rc_receiver_open_bind_window(RC_BIND_WINDOW_MS);
            if (err != ESP_OK) {
                ESP_LOGE(TAG, "open replacement pairing failed: %s", esp_err_to_name(err));
            }
        }

        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(20));
    }
}

void app_main(void)
{
    ESP_ERROR_CHECK(skills_nvs_init());

    ESP_ERROR_CHECK(rc_motor_init());
    ESP_ERROR_CHECK(rc_motor_stop());
    ESP_ERROR_CHECK(rc_servo_init());
    ESP_ERROR_CHECK(rc_servo_center());

    ESP_ERROR_CHECK(rc_battery_init());
    ESP_ERROR_CHECK(rc_receiver_init());
    ESP_ERROR_CHECK(rc_status_led_init());
    ESP_ERROR_CHECK(rc_link_init(on_control, NULL));
    ESP_ERROR_CHECK(skills_gpio_input_init(RC_RX_BOOT_GPIO, GPIO_PULLUP_ONLY));
    s_receiver_id = rc_link_get_device_id();

    ESP_ERROR_CHECK(skills_task_create_pinned(
        output_task, "rx_output", 4096, NULL, 19, NULL, tskNO_AFFINITY));
    ESP_ERROR_CHECK(skills_task_create_pinned(
        telemetry_task, "rx_telemetry", 4096, NULL, 8, NULL, tskNO_AFFINITY));
    ESP_ERROR_CHECK(skills_task_create_pinned(
        led_task, "rx_led", 3072, NULL, 3, NULL, tskNO_AFFINITY));
    ESP_ERROR_CHECK(skills_task_create_pinned(
        bind_button_task, "rx_bind_btn", 3072, NULL, 4, NULL, tskNO_AFFINITY));

    ESP_LOGI(TAG, "receiver started, id=%08lx", (unsigned long)s_receiver_id);
}
