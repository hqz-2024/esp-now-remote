#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define RC_PROTOCOL_MAGIC                   0xA55AU
#define RC_CONTROL_FRAME_SIZE               24U
#define RC_TELEMETRY_FRAME_SIZE             24U

typedef enum {
    RC_FRAME_CONTROL = 1,
    RC_FRAME_TELEMETRY = 2,
} rc_frame_type_t;

typedef enum {
    RC_BUTTON_A = 1U << 0,
    RC_BUTTON_B = 1U << 1,
    RC_BUTTON_C = 1U << 2,
    RC_BUTTON_D = 1U << 3,
    RC_BUTTON_JOY1 = 1U << 4,
    RC_BUTTON_JOY2 = 1U << 5,
} rc_button_bits_t;

typedef enum {
    RC_FLAG_ARMED = 1U << 0,
    RC_FLAG_BIND_REQUEST = 1U << 1,
    RC_FLAG_RATE_HIGH = 1U << 2,
    RC_FLAG_EXPO = 1U << 3,
    RC_FLAG_TRIM_MODE = 1U << 4,
} rc_control_flags_t;

typedef enum {
    RC_RX_STATUS_BOOT = 0,
    RC_RX_STATUS_BIND_WINDOW = 1,
    RC_RX_STATUS_LINKED = 2,
    RC_RX_STATUS_FAILSAFE = 3,
} rc_receiver_status_t;

typedef struct __attribute__((packed)) {
    uint16_t magic;
    uint8_t version;
    uint8_t type;
    uint32_t device_id;
    uint16_t sequence;
    uint16_t throttle_permille;
    int16_t steering_permille;
    int16_t servo1_permille;
    int16_t servo2_permille;
    uint8_t buttons;
    uint8_t flags;
    uint16_t battery_mv;
    uint16_t crc;
} rc_control_frame_t;

typedef struct __attribute__((packed)) {
    uint16_t magic;
    uint8_t version;
    uint8_t type;
    uint32_t receiver_id;
    uint16_t sequence;
    uint16_t last_control_sequence;
    uint16_t accepted_frames;
    uint16_t dropped_frames;
    uint16_t battery_mv;
    int8_t rssi_dbm;
    uint8_t status;
    uint16_t flags;
    uint16_t crc;
} rc_telemetry_frame_t;

_Static_assert(sizeof(rc_control_frame_t) == RC_CONTROL_FRAME_SIZE, "control frame size mismatch");
_Static_assert(sizeof(rc_telemetry_frame_t) == RC_TELEMETRY_FRAME_SIZE, "telemetry frame size mismatch");

/* Compute CRC16-CCITT over a byte range. */
uint16_t rc_protocol_crc16(const void *data, size_t len);

/* Fill the common header and append CRC to a control frame. */
esp_err_t rc_protocol_build_control(
    rc_control_frame_t *frame,
    uint32_t device_id,
    uint16_t sequence,
    uint16_t throttle_permille,
    int16_t steering_permille,
    int16_t servo1_permille,
    int16_t servo2_permille,
    uint8_t buttons,
    uint8_t flags,
    uint16_t battery_mv);

/* Fill the common header and append CRC to a telemetry frame. */
esp_err_t rc_protocol_build_telemetry(
    rc_telemetry_frame_t *frame,
    uint32_t receiver_id,
    uint16_t sequence,
    uint16_t last_control_sequence,
    uint16_t accepted_frames,
    uint16_t dropped_frames,
    uint16_t battery_mv,
    int8_t rssi_dbm,
    rc_receiver_status_t status,
    uint16_t flags);

/* Validate magic, version, type and CRC for a received frame. */
bool rc_protocol_validate_control(const rc_control_frame_t *frame);
bool rc_protocol_validate_telemetry(const rc_telemetry_frame_t *frame);

/* Check sequence progress using signed wrap-around arithmetic. */
bool rc_protocol_sequence_is_newer(uint16_t incoming, uint16_t previous, bool has_previous);

/* Apply rate and expo shaping to a normalized channel. */
int16_t rc_protocol_shape_channel(int16_t value, bool high_rate, bool expo);

#ifdef __cplusplus
}
#endif
