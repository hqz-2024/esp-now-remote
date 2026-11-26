#include "rc_motor.h"

#include "app_config.h"
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "esp_check.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "rc_motor";
static bool s_initialized;

/* Convert a normalized output to a clamped LEDC duty. */
static uint32_t output_to_duty(float value)
{
    if (value <= 0.0f) {
        return 0;
    }
    if (value > 1.0f) {
        value = 1.0f;
    }
    if (value < RC_MOTOR_START_THRESHOLD) {
        value = RC_MOTOR_START_DUTY;
    }
    return (uint32_t)(value * (float)RC_MOTOR_PWM_MAX);
}

esp_err_t rc_motor_init(void)
{
    if (s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    const gpio_config_t hold_off = {
        .pin_bit_mask = (1ULL << RC_RX_MOTOR1_GPIO) | (1ULL << RC_RX_MOTOR2_GPIO),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_ENABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&hold_off), TAG, "hold motor gates low");
    ESP_RETURN_ON_ERROR(gpio_set_level(RC_RX_MOTOR1_GPIO, 0), TAG, "motor 1 gate low");
    ESP_RETURN_ON_ERROR(gpio_set_level(RC_RX_MOTOR2_GPIO, 0), TAG, "motor 2 gate low");
    vTaskDelay(pdMS_TO_TICKS(20));

    const ledc_timer_config_t timer = {
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .duty_resolution = RC_MOTOR_PWM_RES,
        .timer_num = LEDC_TIMER_0,
        .freq_hz = RC_MOTOR_PWM_FREQ_HZ,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    ESP_RETURN_ON_ERROR(ledc_timer_config(&timer), TAG, "motor timer");

    const ledc_channel_config_t channel1 = {
        .gpio_num = RC_RX_MOTOR1_GPIO,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel = LEDC_CHANNEL_0,
        .intr_type = LEDC_INTR_DISABLE,
        .timer_sel = LEDC_TIMER_0,
        .duty = 0,
        .hpoint = 0,
    };
    const ledc_channel_config_t channel2 = {
        .gpio_num = RC_RX_MOTOR2_GPIO,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel = LEDC_CHANNEL_1,
        .intr_type = LEDC_INTR_DISABLE,
        .timer_sel = LEDC_TIMER_0,
        .duty = 0,
        .hpoint = 0,
    };
    ESP_RETURN_ON_ERROR(ledc_channel_config(&channel1), TAG, "motor 1");
    ESP_RETURN_ON_ERROR(
        ledc_stop(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, 0),
        TAG,
        "motor 1 idle low");
    ESP_RETURN_ON_ERROR(ledc_channel_config(&channel2), TAG, "motor 2");
    ESP_RETURN_ON_ERROR(
        ledc_stop(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1, 0),
        TAG,
        "motor 2 idle low");
    s_initialized = true;
    return ESP_OK;
}

esp_err_t rc_motor_set_normalized(float left, float right)
{
    if (!s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    ESP_RETURN_ON_ERROR(
        ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, output_to_duty(left)),
        TAG,
        "set motor 1 duty");
    ESP_RETURN_ON_ERROR(
        ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0),
        TAG,
        "update motor 1 duty");
    ESP_RETURN_ON_ERROR(
        ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1, output_to_duty(right)),
        TAG,
        "set motor 2 duty");
    return ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1);
}

esp_err_t rc_motor_stop(void)
{
    if (!s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    ESP_RETURN_ON_ERROR(
        ledc_stop(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, 0),
        TAG,
        "stop motor 1");
    return ledc_stop(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1, 0);
}
