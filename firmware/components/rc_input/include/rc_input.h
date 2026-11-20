#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int16_t left_x;
    int16_t left_y;
    int16_t right_x;
    int16_t right_y;
    uint16_t battery_mv;
    uint8_t buttons;
    uint8_t short_events;
    uint8_t long_events;
    uint8_t bind_event;
    bool pca9554_ok;
} rc_input_state_t;

/* Initialize ADC, PCA9554 and saved joystick centers. */
esp_err_t rc_input_init(void);

/* Collect centered joystick samples and persist new center calibration. */
esp_err_t rc_input_calibrate_centers(uint32_t sample_count);

/* Return whether a persisted center calibration was loaded. */
bool rc_input_centers_ready(void);

/* Read joystick channels, battery voltage and debounced button events. */
esp_err_t rc_input_read(rc_input_state_t *state);

/* Return true when the PCA9554 has answered within the last second. */
bool rc_input_buttons_healthy(void);

#ifdef __cplusplus
}
#endif
