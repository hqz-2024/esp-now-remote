#include "rc_input.h"

#include <stddef.h>
#include <string.h>

#include "app_config.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "nvs.h"
#include "rc_protocol.h"

static const char *TAG = "rc_input";

#define PCA9554_REG_INPUT       0x00
#define PCA9554_REG_CONFIG      0x03
#define I2C_TIMEOUT_MS          40
#define BUTTON_COUNT            6U
#define AXIS_COUNT              4U
#define JOY_ADC_SAMPLES         3U

typedef enum {
    BUTTON_IDX_A = 0,
    BUTTON_IDX_B,
    BUTTON_IDX_C,
    BUTTON_IDX_D,
    BUTTON_IDX_JOY1,
    BUTTON_IDX_JOY2,
} button_index_t;

typedef struct {
    bool raw;
    bool stable;
    bool long_fired;
    bool bind_fired;
    int64_t raw_changed_us;
    int64_t pressed_us;
} button_state_t;

static adc_oneshot_unit_handle_t s_adc;
static adc_cali_handle_t s_cali[AXIS_COUNT + 1];
static bool s_cali_valid[AXIS_COUNT + 1];
static i2c_master_bus_handle_t s_i2c_bus;
static i2c_master_dev_handle_t s_pca;
static uint16_t s_pca_addr;
static bool s_pca_ok;
static int64_t s_pca_last_ok_us;
static int64_t s_pca_last_recovery_us;
static bool s_bus_scanned;
static uint16_t s_center_mv[AXIS_COUNT];
static bool s_centers_ready;
static float s_filtered_mv[AXIS_COUNT];
static button_state_t s_buttons[BUTTON_COUNT];
static SemaphoreHandle_t s_lock;
static bool s_initialized;
static int64_t s_last_axis_log_us;

static const adc_channel_t s_axis_channels[AXIS_COUNT] = {
    ADC_CHANNEL_0,
    ADC_CHANNEL_1,
    ADC_CHANNEL_2,
    ADC_CHANNEL_3,
};

typedef struct {
    int16_t minimum;
    int16_t center;
    int16_t maximum;
} axis_calibration_t;

static const axis_calibration_t s_axis_calibration[AXIS_COUNT] = {
    {RC_AXIS_LX_MIN_OUT, RC_AXIS_LX_CENTER_OUT, RC_AXIS_LX_MAX_OUT},
    {RC_AXIS_LY_MIN_OUT, RC_AXIS_LY_CENTER_OUT, RC_AXIS_LY_MAX_OUT},
    {RC_AXIS_RX_MIN_OUT, RC_AXIS_RX_CENTER_OUT, RC_AXIS_RX_MAX_OUT},
    {RC_AXIS_RY_MIN_OUT, RC_AXIS_RY_CENTER_OUT, RC_AXIS_RY_MAX_OUT},
};

static const char *const s_button_names[BUTTON_COUNT] = {
    "A",
    "B",
    "C",
    "D",
    "JOY1",
    "JOY2",
};

/* Create ADC calibration for a channel when the target supports it. */
static bool init_calibration(adc_channel_t channel, adc_cali_handle_t *out_handle)
{
    adc_cali_handle_t handle = NULL;
    esp_err_t err = ESP_ERR_NOT_SUPPORTED;

#if ADC_CALI_SCHEME_CURVE_FITTING_SUPPORTED
    const adc_cali_curve_fitting_config_t curve_cfg = {
        .unit_id = ADC_UNIT_1,
        .chan = channel,
        .atten = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    err = adc_cali_create_scheme_curve_fitting(&curve_cfg, &handle);
#elif ADC_CALI_SCHEME_LINE_FITTING_SUPPORTED
    const adc_cali_line_fitting_config_t line_cfg = {
        .unit_id = ADC_UNIT_1,
        .atten = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    err = adc_cali_create_scheme_line_fitting(&line_cfg, &handle);
#endif

    if (err == ESP_OK) {
        *out_handle = handle;
        return true;
    }

    ESP_LOGW(TAG, "ADC channel %d calibration unavailable: %s", channel, esp_err_to_name(err));
    *out_handle = NULL;
    return false;
}

/* Convert one ADC channel to millivolts using calibration when available. */
static esp_err_t read_channel_mv(size_t index, int *out_mv)
{
    if (index >= AXIS_COUNT + 1 || out_mv == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    const adc_channel_t channel = index < AXIS_COUNT ? s_axis_channels[index] : ADC_CHANNEL_4;
    int raw = 0;
    ESP_RETURN_ON_ERROR(adc_oneshot_read(s_adc, channel, &raw), TAG, "ADC read");

    if (s_cali_valid[index]) {
        return adc_cali_raw_to_voltage(s_cali[index], raw, out_mv);
    }

    *out_mv = (raw * 3100) / 4095;
    return ESP_OK;
}

/* Average a calibrated ADC channel to reduce joystick and battery noise. */
static esp_err_t read_average_mv(size_t index, uint32_t samples, int *out_mv)
{
    if (out_mv == NULL || samples == 0) {
        return ESP_ERR_INVALID_ARG;
    }

    int64_t sum = 0;
    for (uint32_t i = 0; i < samples; ++i) {
        int mv = 0;
        ESP_RETURN_ON_ERROR(read_channel_mv(index, &mv), TAG, "average ADC read");
        sum += mv;
    }
    *out_mv = (int)(sum / samples);
    return ESP_OK;
}

/* Persist the four joystick center voltages in NVS. */
static esp_err_t save_centers(void)
{
    nvs_handle_t nvs;
    esp_err_t err = nvs_open(RC_NVS_NAMESPACE, NVS_READWRITE, &nvs);
    if (err != ESP_OK) {
        return err;
    }
    err = nvs_set_blob(nvs, RC_NVS_KEY_JOY_CENTER, s_center_mv, sizeof(s_center_mv));
    if (err == ESP_OK) {
        err = nvs_commit(nvs);
    }
    nvs_close(nvs);
    return err;
}

/* Load saved joystick centers; missing data is not treated as a fatal error. */
static bool load_centers(void)
{
    nvs_handle_t nvs;
    if (nvs_open(RC_NVS_NAMESPACE, NVS_READONLY, &nvs) != ESP_OK) {
        return false;
    }

    size_t length = sizeof(s_center_mv);
    const esp_err_t err = nvs_get_blob(nvs, RC_NVS_KEY_JOY_CENTER, s_center_mv, &length);
    nvs_close(nvs);
    if (err != ESP_OK || length != sizeof(s_center_mv)) {
        return false;
    }
    for (size_t i = 0; i < AXIS_COUNT; ++i) {
        if (s_center_mv[i] < 100 || s_center_mv[i] > 2400) {
            return false;
        }
    }
    return true;
}

/* Write one PCA9554 register. */
static esp_err_t pca_write_reg(uint8_t reg, uint8_t value)
{
    if (s_pca == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    const uint8_t data[2] = {reg, value};
    return i2c_master_transmit(s_pca, data, sizeof(data), I2C_TIMEOUT_MS);
}

/* Read one PCA9554 register. */
static esp_err_t pca_read_reg(uint8_t reg, uint8_t *value)
{
    if (s_pca == NULL || value == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    return i2c_master_transmit_receive(s_pca, &reg, 1, value, 1, I2C_TIMEOUT_MS);
}

/* Check idle levels and detect a gross SDA/SCL short before handing pins to the I2C driver. */
static void preflight_i2c_gpio(void)
{
    const gpio_config_t pin_cfg = {
        .pin_bit_mask = (1ULL << RC_TX_I2C_SDA_GPIO) | (1ULL << RC_TX_I2C_SCL_GPIO),
        .mode = GPIO_MODE_INPUT_OUTPUT_OD,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    if (gpio_config(&pin_cfg) != ESP_OK ||
        gpio_set_level(RC_TX_I2C_SDA_GPIO, 1) != ESP_OK ||
        gpio_set_level(RC_TX_I2C_SCL_GPIO, 1) != ESP_OK) {
        ESP_LOGW(TAG, "I2C GPIO preflight setup failed");
        return;
    }

    vTaskDelay(pdMS_TO_TICKS(2));
    const int idle_sda = gpio_get_level(RC_TX_I2C_SDA_GPIO);
    const int idle_scl = gpio_get_level(RC_TX_I2C_SCL_GPIO);
    ESP_LOGI(
        TAG,
        "I2C preflight: SDA(GPIO%d)=%d SCL(GPIO%d)=%d",
        RC_TX_I2C_SDA_GPIO,
        idle_sda,
        RC_TX_I2C_SCL_GPIO,
        idle_scl);

    gpio_set_level(RC_TX_I2C_SDA_GPIO, 0);
    vTaskDelay(pdMS_TO_TICKS(1));
    const int scl_while_sda_low = gpio_get_level(RC_TX_I2C_SCL_GPIO);
    gpio_set_level(RC_TX_I2C_SDA_GPIO, 1);

    gpio_set_level(RC_TX_I2C_SCL_GPIO, 0);
    vTaskDelay(pdMS_TO_TICKS(1));
    const int sda_while_scl_low = gpio_get_level(RC_TX_I2C_SDA_GPIO);
    gpio_set_level(RC_TX_I2C_SCL_GPIO, 1);

    if (idle_sda != 1 || idle_scl != 1 || scl_while_sda_low != 1 || sda_while_scl_low != 1) {
        ESP_LOGE(
            TAG,
            "I2C line fault: idle SDA/SCL=%d/%d, cross SCL/SDA=%d/%d",
            idle_sda,
            idle_scl,
            scl_while_sda_low,
            sda_while_scl_low);
    }
}

/* Scan the 7-bit address space once when no supported PCA9554 address ACKs. */
static void scan_i2c_bus_once(void)
{
    if (s_bus_scanned || s_i2c_bus == NULL) {
        return;
    }
    s_bus_scanned = true;

    char found[96] = {0};
    size_t used = 0;
    for (uint16_t address = 0x08; address < 0x78; ++address) {
        if (i2c_master_probe(s_i2c_bus, address, 5) == ESP_OK) {
            const int written = snprintf(
                found + used,
                sizeof(found) - used,
                "%s0x%02x",
                used == 0 ? "" : " ",
                address);
            if (written > 0 && (size_t)written < sizeof(found) - used) {
                used += (size_t)written;
            }
        }
    }

    if (used == 0) {
        ESP_LOGW(TAG, "I2C scan found no ACKing device from 0x08 to 0x77");
    } else {
        ESP_LOGW(TAG, "I2C scan found: %s", found);
    }
}

/* Detect either the normal PCA9554 (0x20 base) or PCA9554A (0x38 base). */
static esp_err_t select_pca9554_address(void)
{
    if (s_pca_addr != 0) {
        return ESP_OK;
    }

    const uint16_t candidates[] = {
        RC_TX_PCA9554_ADDR,
        RC_TX_PCA9554_ADDR_A,
    };
    for (size_t i = 0; i < sizeof(candidates) / sizeof(candidates[0]); ++i) {
        const esp_err_t err = i2c_master_probe(s_i2c_bus, candidates[i], 50);
        ESP_LOGI(TAG, "I2C probe 0x%02x: %s", candidates[i], esp_err_to_name(err));
        if (err == ESP_OK) {
            s_pca_addr = candidates[i];
            return ESP_OK;
        }
    }

    scan_i2c_bus_once();
    return ESP_ERR_NOT_FOUND;
}

/* Create the I2C bus/device once and configure the PCA9554 as six active-low inputs. */
static esp_err_t init_pca9554(void)
{
    if (s_i2c_bus == NULL) {
        preflight_i2c_gpio();
        const i2c_master_bus_config_t bus_cfg = {
            .i2c_port = I2C_NUM_0,
            .sda_io_num = RC_TX_I2C_SDA_GPIO,
            .scl_io_num = RC_TX_I2C_SCL_GPIO,
            .clk_source = I2C_CLK_SRC_DEFAULT,
            .glitch_ignore_cnt = 7,
            .flags.enable_internal_pullup = false,
        };
        ESP_RETURN_ON_ERROR(i2c_new_master_bus(&bus_cfg, &s_i2c_bus), TAG, "create I2C bus");
    }

    if (s_pca == NULL) {
        ESP_RETURN_ON_ERROR(select_pca9554_address(), TAG, "probe PCA9554");
        const i2c_device_config_t dev_cfg = {
            .dev_addr_length = I2C_ADDR_BIT_LEN_7,
            .device_address = s_pca_addr,
            .scl_speed_hz = RC_TX_I2C_HZ,
        };
        ESP_RETURN_ON_ERROR(i2c_master_bus_add_device(s_i2c_bus, &dev_cfg, &s_pca), TAG, "add PCA9554");
    }

    ESP_RETURN_ON_ERROR(pca_write_reg(PCA9554_REG_CONFIG, 0xFF), TAG, "PCA9554 config");
    uint8_t config = 0;
    uint8_t input = 0xFF;
    ESP_RETURN_ON_ERROR(pca_read_reg(PCA9554_REG_CONFIG, &config), TAG, "PCA9554 config readback");
    ESP_RETURN_ON_ERROR(pca_read_reg(PCA9554_REG_INPUT, &input), TAG, "PCA9554 input readback");
    if (config != 0xFF) {
        ESP_LOGW(TAG, "PCA9554 config readback=0x%02x, expected 0xff", config);
    }

    s_pca_ok = true;
    s_pca_last_ok_us = esp_timer_get_time();
    ESP_LOGI(TAG, "PCA9554 ready at 0x%02x, config=0x%02x input=0x%02x", s_pca_addr, config, input);
    return ESP_OK;
}

/* Retry a failed expander at low rate so a startup transient does not disable all buttons. */
static void recover_pca9554_if_due(int64_t now)
{
    if (s_pca_ok || (now - s_pca_last_recovery_us) < 1000000LL) {
        return;
    }

    s_pca_last_recovery_us = now;
    const esp_err_t err = init_pca9554();
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "PCA9554 recovered");
    } else {
        ESP_LOGW(TAG, "PCA9554 recovery failed: %s", esp_err_to_name(err));
    }
}

/* Convert active-low PCA9554 pins into the logical button bit order. */
static uint8_t decode_buttons(uint8_t input_register)
{
    const uint8_t pressed_pins = (uint8_t)(~input_register);
    uint8_t buttons = 0;
    if (pressed_pins & (1U << 1)) {
        buttons |= RC_BUTTON_A;
    }
    if (pressed_pins & (1U << 2)) {
        buttons |= RC_BUTTON_B;
    }
    if (pressed_pins & (1U << 3)) {
        buttons |= RC_BUTTON_C;
    }
    if (pressed_pins & (1U << 4)) {
        buttons |= RC_BUTTON_D;
    }
    if (pressed_pins & (1U << 5)) {
        buttons |= RC_BUTTON_JOY1;
    }
    if (pressed_pins & (1U << 6)) {
        buttons |= RC_BUTTON_JOY2;
    }
    return buttons;
}

/* Convert a debounced button bitfield into short/long event transitions. */
static void update_button_events(uint8_t buttons, uint8_t *short_events, uint8_t *long_events, uint8_t *bind_event)
{
    const int64_t now = esp_timer_get_time();
    const uint8_t masks[BUTTON_COUNT] = {
        RC_BUTTON_A,
        RC_BUTTON_B,
        RC_BUTTON_C,
        RC_BUTTON_D,
        RC_BUTTON_JOY1,
        RC_BUTTON_JOY2,
    };

    *short_events = 0;
    *long_events = 0;
    *bind_event = 0;

    for (size_t i = 0; i < BUTTON_COUNT; ++i) {
        button_state_t *state = &s_buttons[i];
        const bool raw = (buttons & masks[i]) != 0;
        if (raw != state->raw) {
            state->raw = raw;
            state->raw_changed_us = now;
        }

        if ((now - state->raw_changed_us) < (int64_t)RC_BUTTON_DEBOUNCE_MS * 1000LL) {
            continue;
        }

        if (state->stable != raw) {
            state->stable = raw;
            if (raw) {
                state->pressed_us = now;
                state->long_fired = false;
                state->bind_fired = false;
            } else if ((now - state->pressed_us) < (int64_t)RC_BUTTON_LONG_MS * 1000LL) {
                *short_events |= masks[i];
            }
            ESP_LOGI(TAG, "button %s %s", s_button_names[i], raw ? "down" : "up");
        }

        if (state->stable && !state->long_fired &&
            (now - state->pressed_us) >= (int64_t)RC_BUTTON_LONG_MS * 1000LL) {
            state->long_fired = true;
            *long_events |= masks[i];
        }

        if (i == BUTTON_IDX_D && state->stable && !state->bind_fired &&
            (now - state->pressed_us) >= (int64_t)RC_BIND_LONG_MS * 1000LL) {
            state->bind_fired = true;
            *bind_event |= RC_BUTTON_D;
            ESP_LOGI(TAG, "button D held for %u ms, bind event generated", RC_BIND_LONG_MS);
        }
    }
}

/* Map one measured axis output range to the full -1000..1000 control range. */
static int16_t calibrate_axis_range(size_t index, int value)
{
    const axis_calibration_t *cal = &s_axis_calibration[index];
    if (value <= cal->center) {
        const int span = cal->center - cal->minimum;
        if (span <= 0) {
            return -1000;
        }
        value = (value - cal->center) * 1000 / span;
    } else {
        const int span = cal->maximum - cal->center;
        if (span <= 0) {
            return 1000;
        }
        value = (value - cal->center) * 1000 / span;
    }
    if (value > 1000) {
        return 1000;
    }
    if (value < -1000) {
        return -1000;
    }
    return (int16_t)value;
}

/* Normalize a filtered joystick voltage around its measured center. */
static int16_t normalize_axis(size_t index, int mv)
{
    const int center = s_center_mv[index];
    const int delta = mv - center;
    if (delta >= -RC_JOY_DEADZONE_MV && delta <= RC_JOY_DEADZONE_MV) {
        return 0;
    }

    const int span = delta > 0
        ? RC_JOY_ADC_MAX_MV - center - RC_JOY_DEADZONE_MV
        : center - RC_JOY_DEADZONE_MV;
    if (span <= 0) {
        return 0;
    }

    const int usable_delta = delta > 0
        ? delta - RC_JOY_DEADZONE_MV
        : delta + RC_JOY_DEADZONE_MV;
    int value = (usable_delta * 1000) / span;
    value = calibrate_axis_range(index, value);

    const bool invert[AXIS_COUNT] = {
        RC_JOY_LX_INVERT,
        RC_JOY_LY_INVERT,
        RC_JOY_RX_INVERT,
        RC_JOY_RY_INVERT,
    };
    return (int16_t)(invert[index] ? -value : value);
}

esp_err_t rc_input_init(void)
{
    if (s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    s_lock = xSemaphoreCreateMutex();
    if (s_lock == NULL) {
        return ESP_ERR_NO_MEM;
    }

    const adc_oneshot_unit_init_cfg_t unit_cfg = {
        .unit_id = ADC_UNIT_1,
    };
    ESP_RETURN_ON_ERROR(adc_oneshot_new_unit(&unit_cfg, &s_adc), TAG, "create ADC unit");

    const adc_oneshot_chan_cfg_t chan_cfg = {
        .atten = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    for (size_t i = 0; i < AXIS_COUNT; ++i) {
        ESP_RETURN_ON_ERROR(adc_oneshot_config_channel(s_adc, s_axis_channels[i], &chan_cfg), TAG, "ADC axis config");
        s_cali_valid[i] = init_calibration(s_axis_channels[i], &s_cali[i]);
    }
    ESP_RETURN_ON_ERROR(adc_oneshot_config_channel(s_adc, ADC_CHANNEL_4, &chan_cfg), TAG, "ADC battery config");
    s_cali_valid[AXIS_COUNT] = init_calibration(ADC_CHANNEL_4, &s_cali[AXIS_COUNT]);

    const esp_err_t pca_err = init_pca9554();
    if (pca_err != ESP_OK) {
        ESP_LOGE(TAG, "PCA9554 unavailable, buttons disabled: %s", esp_err_to_name(pca_err));
        s_pca_ok = false;
    }

    s_centers_ready = load_centers();
    if (!s_centers_ready) {
        ESP_LOGW(TAG, "joystick centers are not calibrated yet");
    } else {
        for (size_t axis = 0; axis < AXIS_COUNT; ++axis) {
            s_filtered_mv[axis] = s_center_mv[axis];
        }
    }
    s_initialized = true;
    return ESP_OK;
}

esp_err_t rc_input_calibrate_centers(uint32_t sample_count)
{
    if (!s_initialized || sample_count < 20) {
        return ESP_ERR_INVALID_ARG;
    }

    ESP_LOGI(TAG, "keep sticks centered while calibrating");
    int64_t sums[AXIS_COUNT] = {0};
    for (uint32_t sample = 0; sample < sample_count; ++sample) {
        for (size_t axis = 0; axis < AXIS_COUNT; ++axis) {
            int mv = 0;
            ESP_RETURN_ON_ERROR(read_channel_mv(axis, &mv), TAG, "calibration read");
            sums[axis] += mv;
        }
        vTaskDelay(pdMS_TO_TICKS(5));
    }

    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(200)) != pdTRUE) {
        return ESP_ERR_TIMEOUT;
    }
    for (size_t axis = 0; axis < AXIS_COUNT; ++axis) {
        s_center_mv[axis] = (uint16_t)(sums[axis] / sample_count);
        s_filtered_mv[axis] = s_center_mv[axis];
    }
    s_centers_ready = true;
    xSemaphoreGive(s_lock);

    return save_centers();
}

bool rc_input_centers_ready(void)
{
    return s_centers_ready;
}

esp_err_t rc_input_read(rc_input_state_t *state)
{
    if (!s_initialized || state == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    int axis_mv[AXIS_COUNT] = {0};
    for (size_t axis = 0; axis < AXIS_COUNT; ++axis) {
        ESP_RETURN_ON_ERROR(read_average_mv(axis, JOY_ADC_SAMPLES, &axis_mv[axis]), TAG, "joystick read");
    }

    int battery_adc_mv = 0;
    ESP_RETURN_ON_ERROR(read_average_mv(AXIS_COUNT, 16, &battery_adc_mv), TAG, "battery read");

    const int64_t now = esp_timer_get_time();
    recover_pca9554_if_due(now);

    uint8_t buttons = 0;
    if (s_pca_ok) {
        uint8_t input = 0xFF;
        const esp_err_t i2c_err = pca_read_reg(PCA9554_REG_INPUT, &input);
        if (i2c_err == ESP_OK) {
            s_pca_last_ok_us = now;
            buttons = decode_buttons(input);
        } else if ((now - s_pca_last_ok_us) > 1000000LL) {
            s_pca_ok = false;
            ESP_LOGE(TAG, "PCA9554 read failed: %s", esp_err_to_name(i2c_err));
        }
    }

    uint8_t short_events = 0;
    uint8_t long_events = 0;
    uint8_t bind_event = 0;
    update_button_events(buttons, &short_events, &long_events, &bind_event);

    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(20)) != pdTRUE) {
        return ESP_ERR_TIMEOUT;
    }

    int filtered_mv[AXIS_COUNT] = {0};
    for (size_t axis = 0; axis < AXIS_COUNT; ++axis) {
        s_filtered_mv[axis] +=
            (axis_mv[axis] - s_filtered_mv[axis]) * RC_JOY_LOWPASS_ALPHA;
        filtered_mv[axis] = (int)(s_filtered_mv[axis] + 0.5f);
    }

    state->left_x = s_centers_ready ? normalize_axis(0, filtered_mv[0]) : 0;
    state->left_y = s_centers_ready ? normalize_axis(1, filtered_mv[1]) : 0;
    state->right_x = s_centers_ready ? normalize_axis(2, filtered_mv[2]) : 0;
    state->right_y = s_centers_ready ? normalize_axis(3, filtered_mv[3]) : 0;
    state->battery_mv = (uint16_t)(
        battery_adc_mv * RC_BATTERY_DIVIDER_NUMERATOR / RC_BATTERY_DIVIDER_DENOMINATOR);
    state->buttons = buttons;
    state->short_events = short_events;
    state->long_events = long_events;
    state->bind_event = bind_event;
    state->pca9554_ok = s_pca_ok;

    xSemaphoreGive(s_lock);

    if ((now - s_last_axis_log_us) >= 500000LL) {
        s_last_axis_log_us = now;
        ESP_LOGI(
            TAG,
            "axis mv LX=%d LY=%d RX=%d RY=%d f LX=%d LY=%d RX=%d RY=%d "
            "out LX=%d LY=%d RX=%d RY=%d",
            axis_mv[0],
            axis_mv[1],
            axis_mv[2],
            axis_mv[3],
            filtered_mv[0],
            filtered_mv[1],
            filtered_mv[2],
            filtered_mv[3],
            state->left_x,
            state->left_y,
            state->right_x,
            state->right_y);
    }
    return ESP_OK;
}

bool rc_input_buttons_healthy(void)
{
    return s_pca_ok && (esp_timer_get_time() - s_pca_last_ok_us) < 1000000LL;
}
