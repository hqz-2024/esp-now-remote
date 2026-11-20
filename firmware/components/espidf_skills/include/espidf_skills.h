#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "driver/gpio.h"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Initialize NVS and recover from a stale or full NVS partition. */
esp_err_t skills_nvs_init(void);

/* Initialize the default event loop and ESP-NETIF. */
esp_err_t skills_event_loop_init(void);

/* Initialize and start Wi-Fi STA. This helper waits until connected or retries expire. */
esp_err_t skills_wifi_sta_start(const char *ssid, const char *password, int max_retry);

/* Return whether the STA connection is currently established. */
bool skills_wifi_is_connected(void);

/* Configure one GPIO as a push-pull output with a safe initial level. */
esp_err_t skills_gpio_output_init(gpio_num_t gpio_num, uint32_t initial_level);

/* Configure one GPIO as an input with the selected pull mode. */
esp_err_t skills_gpio_input_init(gpio_num_t gpio_num, gpio_pull_mode_t pull_mode);

/* Set an already configured GPIO output. */
esp_err_t skills_gpio_set_level(gpio_num_t gpio_num, uint32_t level);

/* Create a FreeRTOS task with an explicit core affinity and error result. */
esp_err_t skills_task_create_pinned(
    TaskFunction_t task_func,
    const char *name,
    uint32_t stack_depth,
    void *arg,
    UBaseType_t priority,
    TaskHandle_t *out_handle,
    BaseType_t core_id);

/* Start HTTPS OTA and restart after a successful image write. */
esp_err_t skills_ota_https_start(const char *url, const char *cert_pem);

#ifdef __cplusplus
}
#endif
