#include "rc_battery.h"

#include <stddef.h>

#include "app_config.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_check.h"
#include "esp_log.h"

static const char *TAG = "rc_battery";
static adc_oneshot_unit_handle_t s_adc;
static adc_cali_handle_t s_cali;
static bool s_cali_valid;
static bool s_initialized;

esp_err_t rc_battery_init(void)
{
    if (s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    const adc_oneshot_unit_init_cfg_t unit_cfg = {
        .unit_id = ADC_UNIT_1,
    };
    ESP_RETURN_ON_ERROR(adc_oneshot_new_unit(&unit_cfg, &s_adc), TAG, "create ADC");

    const adc_oneshot_chan_cfg_t chan_cfg = {
        .atten = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    ESP_RETURN_ON_ERROR(
        adc_oneshot_config_channel(s_adc, ADC_CHANNEL_3, &chan_cfg),
        TAG,
        "configure battery ADC");

#if ADC_CALI_SCHEME_CURVE_FITTING_SUPPORTED
    const adc_cali_curve_fitting_config_t cali_cfg = {
        .unit_id = ADC_UNIT_1,
        .chan = ADC_CHANNEL_3,
        .atten = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    s_cali_valid = adc_cali_create_scheme_curve_fitting(&cali_cfg, &s_cali) == ESP_OK;
#elif ADC_CALI_SCHEME_LINE_FITTING_SUPPORTED
    const adc_cali_line_fitting_config_t cali_cfg = {
        .unit_id = ADC_UNIT_1,
        .atten = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    s_cali_valid = adc_cali_create_scheme_line_fitting(&cali_cfg, &s_cali) == ESP_OK;
#endif

    if (!s_cali_valid) {
        ESP_LOGW(TAG, "ADC calibration unavailable");
    }
    s_initialized = true;
    return ESP_OK;
}

esp_err_t rc_battery_read_mv(uint16_t *battery_mv)
{
    if (!s_initialized || battery_mv == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    int32_t sum_mv = 0;
    for (int sample = 0; sample < 16; ++sample) {
        int raw = 0;
        ESP_RETURN_ON_ERROR(adc_oneshot_read(s_adc, ADC_CHANNEL_3, &raw), TAG, "battery ADC read");
        int pin_mv = 0;
        if (s_cali_valid) {
            ESP_RETURN_ON_ERROR(adc_cali_raw_to_voltage(s_cali, raw, &pin_mv), TAG, "battery calibration");
        } else {
            pin_mv = (raw * 3100) / 4095;
        }
        sum_mv += pin_mv;
    }

    const int average_mv = (int)(sum_mv / 16);
    const int scaled_mv = average_mv * RC_BATTERY_DIVIDER_NUMERATOR / RC_BATTERY_DIVIDER_DENOMINATOR;
    *battery_mv = (uint16_t)(scaled_mv < 0 ? 0 : scaled_mv);
    return ESP_OK;
}
