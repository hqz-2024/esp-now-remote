#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "rc_protocol.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*rc_control_rx_callback_t)(
    const rc_control_frame_t *frame,
    const uint8_t source_mac[6],
    int8_t rssi_dbm);

typedef void (*rc_telemetry_rx_callback_t)(
    const rc_telemetry_frame_t *frame,
    const uint8_t source_mac[6],
    int8_t rssi_dbm);

/* Initialize Wi-Fi STA, ESP-NOW and the fixed RC channel. */
esp_err_t rc_link_init(
    rc_control_rx_callback_t control_callback,
    rc_telemetry_rx_callback_t telemetry_callback);

/* Send a control frame to the broadcast address. */
esp_err_t rc_link_send_control(const rc_control_frame_t *frame);

/* Send telemetry to the bound controller, or broadcast when mac is NULL. */
esp_err_t rc_link_send_telemetry(const uint8_t peer_mac[6], const rc_telemetry_frame_t *frame);

/* Return the lower 32 bits of the ESP32-C3 STA MAC. */
uint32_t rc_link_get_device_id(void);

#ifdef __cplusplus
}
#endif
