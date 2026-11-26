#pragma once

#include <stdint.h>

#include "driver/ledc.h"
#include "driver/spi_master.h"

/*
 * Board and application constants for the ESP-NOW RC system.
 * Keep pin assignments in this file so both firmware projects share one source of truth.
 */

#define RC_PROTOCOL_VERSION                 1U
#define RC_WIFI_CHANNEL                     6U
#define RC_TELEMETRY_INTERVAL_MS            200U
#define RC_CONTROL_INTERVAL_MS              20U
#define RC_INPUT_INTERVAL_MS                5U
#define RC_DISPLAY_INTERVAL_MS              100U
#define RC_OUTPUT_INTERVAL_MS               20U

#define RC_FAILSAFE_TIMEOUT_MS              100U
#define RC_LINK_HEALTH_TIMEOUT_MS           500U
#define RC_ARM_LOW_THROTTLE_PERMILLE        30
#define RC_ARM_STABLE_FRAMES                25U
#define RC_BIND_WINDOW_MS                   30000U
#define RC_BIND_REQUEST_MS                  1200U
#define RC_BIND_BUTTON_DEBOUNCE_MS          50U
#define RC_BIND_BUTTON_LONG_MS              2000U

#define RC_JOY_ADC_MIN_MV                   0
#define RC_JOY_ADC_MAX_MV                   2500
#define RC_JOY_DEADZONE_MV                  300
#define RC_JOY_LOWPASS_ALPHA                0.18f
#define RC_BATTERY_DIVIDER_NUMERATOR        4
#define RC_BATTERY_DIVIDER_DENOMINATOR      1
#define RC_JOY_CENTER_CAL_SAMPLES           160U
#define RC_JOY_LX_INVERT                    0
#define RC_JOY_LY_INVERT                    0
#define RC_JOY_RX_INVERT                    0
#define RC_JOY_RY_INVERT                    0

/*
 * Per-axis endpoint gain correction, relative to the center measured at every
 * boot. Steering and servo values use the previous LOW-rate endpoints after
 * removing the biased center and 0.68 gain; throttle is unshaped already.
 */
#define RC_AXIS_LX_MIN_OUT                 (-600)
#define RC_AXIS_LX_CENTER_OUT              0
#define RC_AXIS_LX_MAX_OUT                 600
#define RC_AXIS_LY_MIN_OUT                 (-300)
#define RC_AXIS_LY_CENTER_OUT              0
#define RC_AXIS_LY_MAX_OUT                 300
#define RC_AXIS_RX_MIN_OUT                 (-600)
#define RC_AXIS_RX_CENTER_OUT              0
#define RC_AXIS_RX_MAX_OUT                 600
#define RC_AXIS_RY_MIN_OUT                 (-600)
#define RC_AXIS_RY_CENTER_OUT              0
#define RC_AXIS_RY_MAX_OUT                 600

#define RC_MOTOR_PWM_FREQ_HZ                25000U
#define RC_MOTOR_PWM_RES                    LEDC_TIMER_10_BIT
#define RC_MOTOR_PWM_MAX                    1023U
#define RC_MOTOR_START_THRESHOLD            0.035f
#define RC_MOTOR_START_DUTY                 0.065f
#define RC_THROTTLE_INTEGRAL_PERMILLE_PER_SECOND 600
#define RC_THROTTLE_SLEW_PER_20MS           0.035f
#define RC_TURN_MIX_GAIN                    0.35f

#define RC_SERVO_FREQ_HZ                    50U
#define RC_SERVO_PWM_RES                    LEDC_TIMER_14_BIT
#define RC_SERVO_PERIOD_US                  20000U
#define RC_SERVO_CENTER_US                  1500U
#define RC_SERVO_TRAVEL_US                  450U

#define RC_BUTTON_DEBOUNCE_MS               60U
#define RC_BUTTON_LONG_MS                   1200U
#define RC_BIND_LONG_MS                     2000U

/* Transmitter board: ESP32-C3FN4. */
#define RC_TX_JOY_LX_GPIO                   0
#define RC_TX_JOY_LY_GPIO                   1
#define RC_TX_JOY_RX_GPIO                   2
#define RC_TX_JOY_RY_GPIO                   3
#define RC_TX_BAT_ADC_GPIO                  4

#define RC_TX_I2C_SDA_GPIO                  20
#define RC_TX_I2C_SCL_GPIO                  21
#define RC_TX_PCA9554_ADDR                  0x20
#define RC_TX_PCA9554_ADDR_A                0x38
#define RC_TX_I2C_HZ                        100000

#define RC_TX_LCD_BLK_GPIO                  5
#define RC_TX_LCD_MOSI_GPIO                 6
#define RC_TX_LCD_SCK_GPIO                  7
#define RC_TX_LCD_DC_GPIO                   8
#define RC_TX_LCD_RST_GPIO                  10
#define RC_TX_LCD_WIDTH                     160
#define RC_TX_LCD_HEIGHT                    80
#define RC_TX_LCD_X_OFFSET                  0
#define RC_TX_LCD_Y_OFFSET                  24
#define RC_TX_LCD_SPI_HOST                  SPI2_HOST
#define RC_TX_LCD_SPI_HZ                    (8 * 1000 * 1000)

/* Receiver board. */
#define RC_RX_MOTOR1_GPIO                   4
#define RC_RX_MOTOR2_GPIO                   6
#define RC_RX_SERVO1_GPIO                   5
#define RC_RX_SERVO2_GPIO                   7
#define RC_RX_STATUS_LED_GPIO               8
#define RC_RX_BOOT_GPIO                     9
#define RC_RX_BAT_ADC_GPIO                  3
#define RC_STATUS_LED_COLOR_ORDER_RGB       1

#define RC_NVS_NAMESPACE                    "rc_nvs"
#define RC_NVS_KEY_REMOTE_MAC               "peer_mac"
#define RC_NVS_KEY_REMOTE_ID                "peer_id"
#define RC_NVS_KEY_JOY_CENTER               "joy_center"
