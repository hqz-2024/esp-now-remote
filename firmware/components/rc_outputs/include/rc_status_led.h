#pragma once

#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Initialize the single WS2812B status LED on the receiver board. */
esp_err_t rc_status_led_init(void);

/* Write one RGB color with 8-bit components. */
esp_err_t rc_status_led_set(uint8_t red, uint8_t green, uint8_t blue);

#ifdef __cplusplus
}
#endif
