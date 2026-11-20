#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "rc_input.h"
#include "rc_protocol.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool armed;
    bool link_ok;
    bool rate_high;
    bool expo;
    bool trim_mode;
    bool bind_requested;
    bool pca9554_ok;
    uint8_t trim_axis;
    int16_t trim[3];
    int16_t left_x;
    int16_t left_y;
    int16_t right_x;
    int16_t right_y;
    int16_t throttle_permille;
    int16_t steering_permille;
    int16_t servo1_permille;
    int16_t servo2_permille;
    uint16_t battery_mv;
    uint16_t receiver_battery_mv;
    uint16_t tx_frames;
    uint16_t tx_sequence;
    uint16_t receiver_accepted_frames;
    uint16_t receiver_dropped_frames;
    uint16_t receiver_last_sequence;
    uint32_t receiver_id;
    int8_t rssi_dbm;
    uint8_t buttons;
    uint8_t receiver_status;
    char message[24];
} rc_control_snapshot_t;

/* Initialize the remote control state machine. */
esp_err_t rc_control_init(void);

/* Apply one sampled joystick/button snapshot and its debounced events. */
esp_err_t rc_control_handle_input(const rc_input_state_t *input);

/* Apply one receiver telemetry frame received over ESP-NOW. */
esp_err_t rc_control_handle_telemetry(const rc_telemetry_frame_t *telemetry);

/* Build the next 50 Hz control frame and advance the transmit sequence. */
esp_err_t rc_control_build_frame(uint32_t device_id, rc_control_frame_t *frame);

/* Copy a consistent display snapshot. */
esp_err_t rc_control_get_snapshot(rc_control_snapshot_t *snapshot);

#ifdef __cplusplus
}
#endif
