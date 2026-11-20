#include "rc_servo.h"

#include "app_config.h"
#include "driver/ledc.h"
#include "esp_check.h"

static const char *TAG = "rc_servo";
static bool s_initialized;

/* Convert a pulse width into a 14-bit duty for a 50 Hz frame. */
static uint32_t pulse_to_duty(unsigned pulse_us)
{
    if (pulse_us < 500) {
        pulse_us = 500;
    } else if (pulse_us > 2500) {
        pulse_us = 2500;
    }
    const uint32_t max_duty = (1U << 14) - 1U;
    return (pulse_us * max_duty) / RC_SERVO_PERIOD_US;
}

esp_err_t rc_servo_init(void)
{
    if (s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    const ledc_timer_config_t timer = {
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .duty_resolution = RC_SERVO_PWM_RES,
        .timer_num = LEDC_TIMER_1,
        .freq_hz = RC_SERVO_FREQ_HZ,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    ESP_RETURN_ON_ERROR(ledc_timer_config(&timer), TAG, "servo timer");

    const ledc_channel_config_t servo1 = {
        .gpio_num = RC_RX_SERVO1_GPIO,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel = LEDC_CHANNEL_2,
        .intr_type = LEDC_INTR_DISABLE,
        .timer_sel = LEDC_TIMER_1,
        .duty = pulse_to_duty(RC_SERVO_CENTER_US),
        .hpoint = 0,
    };
    const ledc_channel_config_t servo2 = {
        .gpio_num = RC_RX_SERVO2_GPIO,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel = LEDC_CHANNEL_3,
        .intr_type = LEDC_INTR_DISABLE,
        .timer_sel = LEDC_TIMER_1,
        .duty = pulse_to_duty(RC_SERVO_CENTER_US),
        .hpoint = 0,
    };
    ESP_RETURN_ON_ERROR(ledc_channel_config(&servo1), TAG, "servo 1");
    ESP_RETURN_ON_ERROR(ledc_channel_config(&servo2), TAG, "servo 2");
    s_initialized = true;
    return ESP_OK;
}

esp_err_t rc_servo_set_us(unsigned servo1_us, unsigned servo2_us)
{
    if (!s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    ESP_RETURN_ON_ERROR(
        ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_2, pulse_to_duty(servo1_us)),
        TAG,
        "set servo 1");
    ESP_RETURN_ON_ERROR(
        ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_2),
        TAG,
        "update servo 1");
    ESP_RETURN_ON_ERROR(
        ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_3, pulse_to_duty(servo2_us)),
        TAG,
        "set servo 2");
    return ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_3);
}

esp_err_t rc_servo_center(void)
{
    return rc_servo_set_us(RC_SERVO_CENTER_US, RC_SERVO_CENTER_US);
}
