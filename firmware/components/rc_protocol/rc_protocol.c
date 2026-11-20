#include "rc_protocol.h"

#include <string.h>

#include "app_config.h"
#include "esp_err.h"

typedef char rc_control_size_check[(sizeof(rc_control_frame_t) == RC_CONTROL_FRAME_SIZE) ? 1 : -1];
typedef char rc_telemetry_size_check[(sizeof(rc_telemetry_frame_t) == RC_TELEMETRY_FRAME_SIZE) ? 1 : -1];

static uint16_t clamp_permille(int32_t value)
{
    if (value < 0) {
        return 0;
    }
    if (value > 1000) {
        return 1000;
    }
    return (uint16_t)value;
}

uint16_t rc_protocol_crc16(const void *data, size_t len)
{
    const uint8_t *bytes = (const uint8_t *)data;
    uint16_t crc = 0xFFFF;
    for (size_t i = 0; i < len; ++i) {
        crc ^= (uint16_t)bytes[i] << 8;
        for (int bit = 0; bit < 8; ++bit) {
            crc = (crc & 0x8000U) ? (uint16_t)((crc << 1) ^ 0x1021U) : (uint16_t)(crc << 1);
        }
    }
    return crc;
}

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
    uint16_t battery_mv)
{
    if (frame == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    memset(frame, 0, sizeof(*frame));
    frame->magic = RC_PROTOCOL_MAGIC;
    frame->version = RC_PROTOCOL_VERSION;
    frame->type = RC_FRAME_CONTROL;
    frame->device_id = device_id;
    frame->sequence = sequence;
    frame->throttle_permille = clamp_permille(throttle_permille);
    frame->steering_permille = steering_permille;
    frame->servo1_permille = servo1_permille;
    frame->servo2_permille = servo2_permille;
    frame->buttons = buttons;
    frame->flags = flags;
    frame->battery_mv = battery_mv;
    frame->crc = rc_protocol_crc16(frame, offsetof(rc_control_frame_t, crc));
    return ESP_OK;
}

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
    uint16_t flags)
{
    if (frame == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    memset(frame, 0, sizeof(*frame));
    frame->magic = RC_PROTOCOL_MAGIC;
    frame->version = RC_PROTOCOL_VERSION;
    frame->type = RC_FRAME_TELEMETRY;
    frame->receiver_id = receiver_id;
    frame->sequence = sequence;
    frame->last_control_sequence = last_control_sequence;
    frame->accepted_frames = accepted_frames;
    frame->dropped_frames = dropped_frames;
    frame->battery_mv = battery_mv;
    frame->rssi_dbm = rssi_dbm;
    frame->status = (uint8_t)status;
    frame->flags = flags;
    frame->crc = rc_protocol_crc16(frame, offsetof(rc_telemetry_frame_t, crc));
    return ESP_OK;
}

bool rc_protocol_validate_control(const rc_control_frame_t *frame)
{
    if (frame == NULL ||
        frame->magic != RC_PROTOCOL_MAGIC ||
        frame->version != RC_PROTOCOL_VERSION ||
        frame->type != RC_FRAME_CONTROL) {
        return false;
    }

    return frame->crc == rc_protocol_crc16(frame, offsetof(rc_control_frame_t, crc));
}

bool rc_protocol_validate_telemetry(const rc_telemetry_frame_t *frame)
{
    if (frame == NULL ||
        frame->magic != RC_PROTOCOL_MAGIC ||
        frame->version != RC_PROTOCOL_VERSION ||
        frame->type != RC_FRAME_TELEMETRY) {
        return false;
    }

    return frame->crc == rc_protocol_crc16(frame, offsetof(rc_telemetry_frame_t, crc));
}

bool rc_protocol_sequence_is_newer(uint16_t incoming, uint16_t previous, bool has_previous)
{
    if (!has_previous) {
        return true;
    }
    return (int16_t)(incoming - previous) > 0;
}

int16_t rc_protocol_shape_channel(int16_t value, bool high_rate, bool expo)
{
    float x = (float)value / 1000.0f;
    if (x > 1.0f) {
        x = 1.0f;
    } else if (x < -1.0f) {
        x = -1.0f;
    }

    const float rate = high_rate ? 1.0f : 0.68f;
    if (expo) {
        x = (0.62f * x) + (0.38f * x * x * x);
    }
    x *= rate;
    return (int16_t)(x * 1000.0f);
}
