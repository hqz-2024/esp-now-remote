#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Configure two 50 Hz servo outputs and move them to center. */
esp_err_t rc_servo_init(void);

/* Set pulse widths in microseconds. Values are clamped to 500-2500 us. */
esp_err_t rc_servo_set_us(unsigned servo1_us, unsigned servo2_us);

/* Move both servos to the configured safe center. */
esp_err_t rc_servo_center(void);

#ifdef __cplusplus
}
#endif
