#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "app_config.h"
#include "esp_check.h"
#include "esp_log.h"
#include "espidf_skills.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "rc_control.h"
#include "rc_display.h"
#include "rc_input.h"
#include "rc_link.h"
#include "rc_protocol.h"

static const char *TAG = "remote_main";
static uint32_t s_device_id;

/* Format millivolts as a compact voltage string. */
static void format_voltage(char *buffer, size_t size, uint16_t millivolts)
{
    snprintf(buffer, size, "%u.%02uV", millivolts / 1000U, (millivolts % 1000U) / 10U);
}

typedef enum {
    HUD_MODE_SAFE = 0,
    HUD_MODE_ARMED,
    HUD_MODE_LINK_LOST,
    HUD_MODE_PAIRING,
    HUD_MODE_TRIM,
    HUD_MODE_BUTTON_FAULT,
} hud_mode_t;

/* Return the display mode using safety-first priority. */
static hud_mode_t get_hud_mode(const rc_control_snapshot_t *state)
{
    if (!state->pca9554_ok) {
        return HUD_MODE_BUTTON_FAULT;
    }
    if (state->bind_requested) {
        return HUD_MODE_PAIRING;
    }
    if (!state->link_ok) {
        return HUD_MODE_LINK_LOST;
    }
    if (state->trim_mode) {
        return HUD_MODE_TRIM;
    }
    if (state->armed) {
        return HUD_MODE_ARMED;
    }
    return HUD_MODE_SAFE;
}

/* Return the text width used by the built-in 5x7 glyph renderer. */
static int text_width(const char *text, uint8_t scale)
{
    if (text == NULL || text[0] == '\0') {
        return 0;
    }
    return ((int)strlen(text) * 6 - 1) * scale;
}

/* Draw horizontally centered text inside a fixed-width region. */
static void draw_text_center(int x, int y, int width, const char *text, uint16_t color, uint8_t scale)
{
    if (text == NULL) {
        return;
    }
    const int offset = (width - text_width(text, scale)) / 2;
    rc_display_draw_text(x + (offset > 0 ? offset : 0), y, text, color, scale);
}

/* Draw a filled panel with a one-pixel border. */
static void draw_panel(int x, int y, int width, int height, uint16_t border)
{
    rc_display_fill_rect(x, y, width, height, RC_COLOR_HUD_PANEL);
    rc_display_draw_rect(x, y, width, height, border);
}

/* Draw a one- or two-pixel perimeter around the complete display. */
static void draw_screen_border(uint16_t color, int thickness)
{
    for (int i = 0; i < thickness; ++i) {
        rc_display_draw_rect(i, i, RC_TX_LCD_WIDTH - 2 * i, RC_TX_LCD_HEIGHT - 2 * i, color);
    }
}

/* Format a signed channel as a compact three-digit percent value. */
static void format_channel(char *buffer, size_t size, int16_t value)
{
    int compact = value / 10;
    if (compact > 100) {
        compact = 100;
    } else if (compact < -100) {
        compact = -100;
    }
    snprintf(buffer, size, "%+04d", compact);
}

/* Draw a vertical fill bar for throttle percentage. */
static void draw_vertical_level(int x, int y, int width, int height, int percent, uint16_t fill)
{
    rc_display_draw_rect(x, y, width, height, RC_COLOR_HUD_BORDER);
    if (percent < 0) {
        percent = 0;
    } else if (percent > 100) {
        percent = 100;
    }
    const int inner_height = height - 4;
    const int fill_height = (inner_height * percent) / 100;
    if (fill_height > 0) {
        rc_display_fill_rect(x + 2, y + height - 2 - fill_height, width - 4, fill_height, fill);
    }
}

/* Draw a centered horizontal level for a signed channel. */
static void draw_horizontal_center(int x, int y, int width, int16_t value, uint16_t fill)
{
    const int center = x + width / 2;
    rc_display_draw_line(x, y, x + width - 1, y, RC_COLOR_HUD_BORDER);
    rc_display_draw_line(center, y - 3, center, y + 3, RC_COLOR_HUD_SECONDARY);
    if (value < -1000) {
        value = -1000;
    } else if (value > 1000) {
        value = 1000;
    }
    const int marker = center + ((int)value * (width - 8)) / 2000;
    rc_display_fill_rect(marker - 1, y - 3, 3, 7, fill);
}

/* Draw a compact footer mode chip. */
static void draw_mode_chip(int x, int y, int width, const char *label, bool active, uint16_t accent)
{
    if (active) {
        rc_display_fill_rect(x, y, width, 10, accent);
        draw_text_center(x, y + 2, width, label, RC_COLOR_HUD_BG, 1);
    } else {
        rc_display_draw_rect(x, y, width, 10, RC_COLOR_HUD_BORDER);
        draw_text_center(x, y + 2, width, label, RC_COLOR_HUD_SECONDARY, 1);
    }
}

/* Render the approved 160x80 flight HUD. */
static void render_screen(const rc_control_snapshot_t *state)
{
    char text[32];
    char channel1[8];
    char channel2[8];
    const hud_mode_t mode = get_hud_mode(state);

    rc_display_clear(RC_COLOR_HUD_BG);

    const char *state_label = "SAFE";
    const char *footer = "MOVE STICK";
    uint16_t state_color = RC_COLOR_HUD_SAFE;
    uint16_t border = RC_COLOR_HUD_BORDER;
    uint16_t header = RC_COLOR_HUD_HEADER;

    switch (mode) {
        case HUD_MODE_ARMED:
            state_label = "ARMED";
            footer = "MOTORS ARMED";
            state_color = RC_COLOR_HUD_ARMED;
            border = RC_COLOR_HUD_ARMED;
            break;
        case HUD_MODE_LINK_LOST:
            state_label = "LOST";
            footer = "MOTORS OFF";
            state_color = RC_COLOR_HUD_FAILSAFE;
            border = RC_COLOR_HUD_FAILSAFE;
            header = RC_COLOR_HUD_FAILSAFE;
            break;
        case HUD_MODE_PAIRING:
            state_label = "PAIRING";
            footer = "HOLD D 2 SEC";
            state_color = RC_COLOR_HUD_CYAN;
            border = RC_COLOR_HUD_CYAN;
            break;
        case HUD_MODE_TRIM:
            state_label = "TRIM";
            footer = "MOVE STICK";
            state_color = RC_COLOR_HUD_CYAN;
            border = RC_COLOR_HUD_CYAN;
            break;
        case HUD_MODE_BUTTON_FAULT:
            state_label = "ERR";
            footer = "BUTTON FAULT";
            state_color = RC_COLOR_HUD_FAILSAFE;
            border = RC_COLOR_HUD_FAILSAFE;
            break;
        case HUD_MODE_SAFE:
        default:
            footer = "THROTTLE ZERO";
            break;
    }

    draw_screen_border(border, mode == HUD_MODE_LINK_LOST ? 2 : 1);
    rc_display_fill_rect(2, 2, RC_TX_LCD_WIDTH - 4, 10, header);
    rc_display_fill_rect(2, 2, 42, 10, state_color);
    draw_text_center(2, 4, 42, state_label, RC_COLOR_HUD_BG, 1);

    if (state->link_ok) {
        rc_display_fill_rect(48, 4, 3, 3, RC_COLOR_HUD_ARMED);
        snprintf(text, sizeof(text), "%dDB", (int)state->rssi_dbm);
        rc_display_draw_text(53, 4, text, RC_COLOR_HUD_PRIMARY, 1);
    } else {
        const uint16_t link_color =
            mode == HUD_MODE_LINK_LOST ? RC_COLOR_HUD_BG : RC_COLOR_HUD_FAILSAFE;
        rc_display_draw_text(49, 4, "NO RX", link_color, 1);
    }
    format_voltage(text, sizeof(text), state->battery_mv);
    uint16_t battery_color = RC_COLOR_HUD_PRIMARY;
    if (mode == HUD_MODE_LINK_LOST) {
        battery_color = RC_COLOR_HUD_BG;
    } else if (state->battery_mv < 3400) {
        battery_color = RC_COLOR_HUD_FAILSAFE;
    }
    rc_display_draw_text(126, 4, text, battery_color, 1);

    draw_panel(2, 14, 50, 45, RC_COLOR_HUD_BORDER);
    draw_panel(54, 14, 50, 45, RC_COLOR_HUD_BORDER);
    draw_panel(106, 14, 52, 45, RC_COLOR_HUD_BORDER);

    rc_display_draw_text(5, 17, "THR", RC_COLOR_HUD_CYAN, 1);
    int throttle_percent = (state->throttle_permille + 5) / 10;
    if (throttle_percent < 0) {
        throttle_percent = 0;
    } else if (throttle_percent > 100) {
        throttle_percent = 100;
    }
    snprintf(text, sizeof(text), "%02d%%", throttle_percent);
    rc_display_draw_text(5, 27, text, RC_COLOR_HUD_PRIMARY, 2);
    draw_vertical_level(
        42,
        23,
        6,
        32,
        throttle_percent,
        state->link_ok ? RC_COLOR_HUD_YELLOW : RC_COLOR_HUD_SECONDARY);

    rc_display_draw_text(57, 17, "STR", RC_COLOR_HUD_CYAN, 1);
    format_channel(channel1, sizeof(channel1), state->steering_permille);
    rc_display_draw_text(56, 27, channel1, RC_COLOR_HUD_PRIMARY, 2);
    draw_horizontal_center(
        57,
        51,
        44,
        state->steering_permille,
        state->link_ok ? RC_COLOR_HUD_CYAN : RC_COLOR_HUD_SECONDARY);

    rc_display_draw_text(109, 17, "SERVO", RC_COLOR_HUD_CYAN, 1);
    rc_display_draw_text(109, 29, "S1", RC_COLOR_HUD_CYAN, 1);
    format_channel(channel1, sizeof(channel1), state->servo1_permille);
    rc_display_draw_text(130, 29, channel1, RC_COLOR_HUD_PRIMARY, 1);
    draw_horizontal_center(
        119,
        39,
        34,
        state->servo1_permille,
        state->link_ok ? RC_COLOR_HUD_CYAN : RC_COLOR_HUD_SECONDARY);
    rc_display_draw_text(109, 45, "S2", RC_COLOR_HUD_CYAN, 1);
    format_channel(channel2, sizeof(channel2), state->servo2_permille);
    rc_display_draw_text(130, 45, channel2, RC_COLOR_HUD_PRIMARY, 1);
    draw_horizontal_center(
        119,
        55,
        34,
        state->servo2_permille,
        state->link_ok ? RC_COLOR_HUD_CYAN : RC_COLOR_HUD_SECONDARY);

    rc_display_draw_line(2, 61, RC_TX_LCD_WIDTH - 3, 61, border);
    rc_display_draw_text(
        2,
        66,
        footer,
        mode == HUD_MODE_LINK_LOST ? RC_COLOR_HUD_FAILSAFE : RC_COLOR_HUD_PRIMARY,
        1);

    uint16_t chip_color = RC_COLOR_HUD_YELLOW;
    for (int i = 0; i < 3; ++i) {
        int x = 0;
        int width = 0;
        const char *label = NULL;
        bool active = false;
        if (i == 0) {
            x = 82;
            width = 14;
            label = "HI";
            active = state->rate_high;
        } else if (i == 1) {
            x = 99;
            width = 29;
            label = "EXPO";
            active = state->expo;
            chip_color = RC_COLOR_HUD_CYAN;
        } else {
            x = 131;
            width = 27;
            label = "TRIM";
            active = state->trim_mode;
            chip_color = RC_COLOR_HUD_CYAN;
        }
        draw_mode_chip(x, 64, width, label, active, chip_color);
    }
}

/* Receive telemetry frames and update the remote state machine. */
static void on_telemetry(
    const rc_telemetry_frame_t *frame,
    const uint8_t source_mac[6],
    int8_t rssi_dbm)
{
    (void)source_mac;
    (void)rssi_dbm;
    const esp_err_t err = rc_control_handle_telemetry(frame);
    if (err != ESP_OK && err != ESP_ERR_INVALID_CRC && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGW(TAG, "telemetry handling failed: %s", esp_err_to_name(err));
    }
}

/* Sample joysticks and buttons at 200 Hz. */
static void input_task(void *arg)
{
    (void)arg;
    TickType_t last_wake = xTaskGetTickCount();
    while (true) {
        rc_input_state_t input = {0};
        const esp_err_t err = rc_input_read(&input);
        if (err == ESP_OK) {
            rc_control_handle_input(&input);
        } else {
            ESP_LOGW(TAG, "input read failed: %s", esp_err_to_name(err));
        }
        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(RC_INPUT_INTERVAL_MS));
    }
}

/* Send a control frame every 20 ms. */
static void control_task(void *arg)
{
    (void)arg;
    TickType_t last_wake = xTaskGetTickCount();
    bool bind_logged = false;
    while (true) {
        rc_control_frame_t frame;
        const esp_err_t build_err = rc_control_build_frame(s_device_id, &frame);
        if (build_err == ESP_OK) {
            const bool bind_requested = (frame.flags & RC_FLAG_BIND_REQUEST) != 0;
            if (bind_requested && !bind_logged) {
                ESP_LOGI(TAG, "TX bind request, device id=%08lx", (unsigned long)frame.device_id);
            }
            bind_logged = bind_requested;
            const esp_err_t send_err = rc_link_send_control(&frame);
            if (send_err != ESP_OK) {
                ESP_LOGW(TAG, "control send failed: %s", esp_err_to_name(send_err));
            }
        }
        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(RC_CONTROL_INTERVAL_MS));
    }
}

/* Render the LCD at 10 Hz. */
static void display_task(void *arg)
{
    (void)arg;
    TickType_t last_wake = xTaskGetTickCount();
    while (true) {
        rc_control_snapshot_t state;
        if (rc_control_get_snapshot(&state) == ESP_OK) {
            render_screen(&state);
            const esp_err_t err = rc_display_flush();
            if (err != ESP_OK) {
                ESP_LOGW(TAG, "display flush failed: %s", esp_err_to_name(err));
            }
        }
        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(RC_DISPLAY_INTERVAL_MS));
    }
}

void app_main(void)
{
    ESP_ERROR_CHECK(skills_nvs_init());
    ESP_ERROR_CHECK(rc_display_init());
    ESP_LOGI(TAG, "LCD orientation: landscape plus 180 degrees, MADCTL=0xa8");

    rc_display_clear(RC_COLOR_BG);
    rc_display_draw_text(20, 24, "ESP-NOW RC", RC_COLOR_CYAN, 2);
    rc_display_draw_text(28, 48, "STARTING", RC_COLOR_WHITE, 1);
    ESP_ERROR_CHECK(rc_display_flush());

    ESP_ERROR_CHECK(rc_input_init());
    if (!rc_input_centers_ready()) {
        rc_display_clear(RC_COLOR_BG);
        rc_display_draw_text(16, 22, "CENTER STICKS", RC_COLOR_YELLOW, 1);
        rc_display_draw_text(40, 44, "CALIBRATING", RC_COLOR_WHITE, 1);
        ESP_ERROR_CHECK(rc_display_flush());
        ESP_ERROR_CHECK(rc_input_calibrate_centers(RC_JOY_CENTER_CAL_SAMPLES));
    }

    ESP_ERROR_CHECK(rc_control_init());
    ESP_ERROR_CHECK(rc_link_init(NULL, on_telemetry));
    s_device_id = rc_link_get_device_id();

    ESP_ERROR_CHECK(skills_task_create_pinned(
        input_task, "rc_input", 4096, NULL, 12, NULL, tskNO_AFFINITY));
    ESP_ERROR_CHECK(skills_task_create_pinned(
        control_task, "rc_control", 4096, NULL, 15, NULL, tskNO_AFFINITY));
    ESP_ERROR_CHECK(skills_task_create_pinned(
        display_task, "rc_display", 4096, NULL, 5, NULL, tskNO_AFFINITY));

    ESP_LOGI(TAG, "remote started, device id=%08lx", (unsigned long)s_device_id);
}
