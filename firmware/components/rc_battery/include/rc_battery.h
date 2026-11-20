#pragma once

#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Initialize the receiver battery ADC on GPIO3 / ADC1 channel 3. */
esp_err_t rc_battery_init(void);

/* Read filtered battery voltage in millivolts. */
esp_err_t rc_battery_read_mv(uint16_t *battery_mv);

#ifdef __cplusplus
}
#endif
