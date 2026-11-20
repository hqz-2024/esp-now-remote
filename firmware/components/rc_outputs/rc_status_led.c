#include "rc_status_led.h"

#include <stdbool.h>
#include <stddef.h>

#include "app_config.h"
#include "driver/rmt_tx.h"
#include "esp_check.h"

#define WS2812_RESOLUTION_HZ 10000000U

static const char *TAG = "status_led";
static rmt_channel_handle_t s_channel;
static rmt_encoder_handle_t s_encoder;
static uint8_t s_pixels[3];
static bool s_initialized;

static const rmt_symbol_word_t s_ws2812_zero = {
    .level0 = 1,
    .duration0 = 3,
    .level1 = 0,
    .duration1 = 9,
};

static const rmt_symbol_word_t s_ws2812_one = {
    .level0 = 1,
    .duration0 = 9,
    .level1 = 0,
    .duration1 = 3,
};

static const rmt_symbol_word_t s_ws2812_reset = {
    .level0 = 0,
    .duration0 = 1500,
    .level1 = 0,
    .duration1 = 1500,
};

/* Encode one WS2812 frame in the color order used by the installed LED. */
static size_t encoder_callback(
    const void *data,
    size_t data_size,
    size_t symbols_written,
    size_t symbols_free,
    rmt_symbol_word_t *symbols,
    bool *done,
    void *arg)
{
    (void)arg;
    if (symbols_free < 8) {
        return 0;
    }

    const size_t data_pos = symbols_written / 8;
    const uint8_t *bytes = (const uint8_t *)data;
    if (data_pos < data_size) {
        size_t symbol_pos = 0;
        for (int bitmask = 0x80; bitmask != 0; bitmask >>= 1) {
            symbols[symbol_pos++] = (bytes[data_pos] & bitmask) ? s_ws2812_one : s_ws2812_zero;
        }
        return symbol_pos;
    }

    symbols[0] = s_ws2812_reset;
    *done = true;
    return 1;
}

esp_err_t rc_status_led_init(void)
{
    if (s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    const rmt_tx_channel_config_t channel_cfg = {
        .clk_src = RMT_CLK_SRC_DEFAULT,
        .gpio_num = RC_RX_STATUS_LED_GPIO,
        .mem_block_symbols = 64,
        .resolution_hz = WS2812_RESOLUTION_HZ,
        .trans_queue_depth = 2,
    };
    ESP_RETURN_ON_ERROR(rmt_new_tx_channel(&channel_cfg, &s_channel), TAG, "RMT channel");

    const rmt_simple_encoder_config_t encoder_cfg = {
        .callback = encoder_callback,
    };
    ESP_RETURN_ON_ERROR(rmt_new_simple_encoder(&encoder_cfg, &s_encoder), TAG, "RMT encoder");
    ESP_RETURN_ON_ERROR(rmt_enable(s_channel), TAG, "RMT enable");
    s_initialized = true;
    return rc_status_led_set(0, 0, 0);
}

esp_err_t rc_status_led_set(uint8_t red, uint8_t green, uint8_t blue)
{
    if (!s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

#if RC_STATUS_LED_COLOR_ORDER_RGB
    s_pixels[0] = red;
    s_pixels[1] = green;
#else
    s_pixels[0] = green;
    s_pixels[1] = red;
#endif
    s_pixels[2] = blue;
    const rmt_transmit_config_t tx_cfg = {
        .loop_count = 0,
    };
    ESP_RETURN_ON_ERROR(
        rmt_transmit(s_channel, s_encoder, s_pixels, sizeof(s_pixels), &tx_cfg),
        TAG,
        "RMT transmit");
    return rmt_tx_wait_all_done(s_channel, 20);
}
