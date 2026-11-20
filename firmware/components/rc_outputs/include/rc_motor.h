#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Configure both low-side motor PWM channels and force them off. */
esp_err_t rc_motor_init(void);

/* Set normalized motor outputs in the range 0.0 to 1.0. */
esp_err_t rc_motor_set_normalized(float left, float right);

/* Immediately drive both motor gates to zero. */
esp_err_t rc_motor_stop(void);

#ifdef __cplusplus
}
#endif
