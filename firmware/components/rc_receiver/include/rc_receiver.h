#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "rc_protocol.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool bound;
    bool link_ok;
    bool armed;
    bool bind_window;
    uint8_t remote_buttons;
    uint8_t remote_flags;
    uint16_t throttle_permille;
    int16_t steering_permille;
    int16_t servo1_permille;
    int16_t servo2_permille;
    uint16_t last_sequence;
    uint16_t accepted_frames;
    uint16_t dropped_frames;
    uint32_t remote_id;
    int8_t rssi_dbm;
    rc_receiver_status_t status;
    uint8_t peer_mac[6];
} rc_receiver_snapshot_t;

/* Load the bound controller identity; an unbound receiver stays ready to pair. */
esp_err_t rc_receiver_init(void);

/* Open a timed replacement-pairing window, normally triggered by holding BOOT. */
esp_err_t rc_receiver_open_bind_window(uint32_t duration_ms);

/* Process one validated control frame received from ESP-NOW. */
esp_err_t rc_receiver_handle_control(
    const rc_control_frame_t *frame,
    const uint8_t source_mac[6],
    int8_t rssi_dbm);

/* Update timeout and armed-state safety conditions. Call at 50 Hz. */
esp_err_t rc_receiver_refresh(void);

/* Fill a telemetry frame using the latest receiver state. */
esp_err_t rc_receiver_build_telemetry(
    rc_telemetry_frame_t *telemetry,
    uint32_t receiver_id,
    uint16_t battery_mv);

/* Copy a consistent receiver snapshot. */
esp_err_t rc_receiver_get_snapshot(rc_receiver_snapshot_t *snapshot);

/* Copy the bound remote MAC and return false while unbound. */
bool rc_receiver_get_peer_mac(uint8_t peer_mac[6]);

#ifdef __cplusplus
}
#endif
