#include "uart_protocol.h"
#include "profile_name.h"

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

enum {
    COMPANION_UART_VERSION_OFFSET = 2U,
    COMPANION_UART_TYPE_OFFSET = 3U,
    COMPANION_UART_SEQUENCE_OFFSET = 4U,
    COMPANION_UART_LENGTH_OFFSET = 8U,
    COMPANION_UART_DEADLINE_OFFSET = 10U,
    COMPANION_UART_REQUEST_ID_OFFSET = 14U,
    COMPANION_UART_INTENT_OFFSET = 18U,
    COMPANION_UART_CRC_OFFSET = 19U,
    COMPANION_UART_MOVEMENT_DIRECTION_OFFSET = 18U,
    COMPANION_UART_MOVEMENT_PERIOD_OFFSET = 19U,
    COMPANION_UART_MOVEMENT_HEIGHT_OFFSET = 21U,
    COMPANION_UART_MOVEMENT_STRIDE_OFFSET = 22U,
    COMPANION_UART_MOVEMENT_CRC_OFFSET = 23U,
    COMPANION_UART_HEARTBEAT_CRC_OFFSET = 10U,
    COMPANION_UART_DECISION_REQUEST_ID_OFFSET = 10U,
    COMPANION_UART_DECISION_VALUE_OFFSET = 14U,
    COMPANION_UART_DECISION_REASON_OFFSET = 15U,
    COMPANION_UART_DECISION_CRC_OFFSET = 16U,
    COMPANION_UART_AFFECT_CONTEXT_OBSERVED_AT_OFFSET = 10U,
    COMPANION_UART_AFFECT_CONTEXT_TTL_OFFSET = 14U,
    COMPANION_UART_AFFECT_CONTEXT_VALENCE_OFFSET = 18U,
    COMPANION_UART_AFFECT_CONTEXT_AROUSAL_OFFSET = 20U,
    COMPANION_UART_AFFECT_CONTEXT_CONFIDENCE_OFFSET = 22U,
    COMPANION_UART_AFFECT_CONTEXT_RELATIONSHIP_OFFSET = 24U,
    COMPANION_UART_AFFECT_CONTEXT_FLAGS_OFFSET = 25U,
    COMPANION_UART_AFFECT_CONTEXT_CRC_OFFSET = 26U,
    COMPANION_UART_AFFECT_CONTEXT_PAYLOAD_SIZE = 16U,
    COMPANION_UART_ASSISTANT_AFFECT_TTL_OFFSET = 10U,
    COMPANION_UART_ASSISTANT_AFFECT_STATE_OFFSET = 14U,
    COMPANION_UART_ASSISTANT_AFFECT_EMOTION_OFFSET = 15U,
    COMPANION_UART_ASSISTANT_AFFECT_CRC_OFFSET = 16U,
    COMPANION_UART_ASSISTANT_AFFECT_PAYLOAD_SIZE = 6U,
    COMPANION_UART_U5_TELEMETRY_FLAGS_OFFSET = 10U,
    COMPANION_UART_U5_TELEMETRY_TEMPERATURE_OFFSET = 12U,
    COMPANION_UART_U5_TELEMETRY_HUMIDITY_OFFSET = 14U,
    COMPANION_UART_U5_TELEMETRY_TOF_OFFSET = 16U,
    COMPANION_UART_U5_TELEMETRY_PITCH_OFFSET = 18U,
    COMPANION_UART_U5_TELEMETRY_ROLL_OFFSET = 20U,
    COMPANION_UART_U5_TELEMETRY_BATTERY_OFFSET = 22U,
    COMPANION_UART_U5_TELEMETRY_SAFETY_OFFSET = 24U,
    COMPANION_UART_U5_TELEMETRY_EXTERNAL_POWER_OFFSET = 25U,
    COMPANION_UART_U5_TELEMETRY_ESP12F_OFFSET = 26U,
    COMPANION_UART_U5_TELEMETRY_CRC_OFFSET = 27U,
    COMPANION_UART_OWNER_PROVISION_NAME_LENGTH_OFFSET = 42U,
    COMPANION_UART_OWNER_PROVISION_NAME_OFFSET = 43U,
    COMPANION_UART_OWNER_PROVISION_CRC_OFFSET = 75U,
    COMPANION_UART_OWNER_RESULT_STATE_OFFSET = 10U,
    COMPANION_UART_OWNER_RESULT_REASON_OFFSET = 11U,
    COMPANION_UART_OWNER_RESULT_CRC_OFFSET = 12U
};

static uint32_t crc32_update(uint32_t crc, uint8_t byte) {
    uint32_t bit;

    crc ^= (uint32_t)byte;
    for (bit = 0U; bit < 8U; ++bit) {
        crc = ((crc & 1U) != 0U) ? ((crc >> 1U) ^ 0xEDB88320U) : (crc >> 1U);
    }
    return crc;
}

static uint32_t crc32_bytes(const uint8_t *bytes, size_t length) {
    uint32_t crc = UINT32_MAX;
    size_t index;

    for (index = 0U; index < length; ++index) {
        crc = crc32_update(crc, bytes[index]);
    }
    return crc ^ UINT32_MAX;
}

static void write_u16_le(uint8_t *bytes, uint16_t value) {
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8U);
}

static void write_u32_le(uint8_t *bytes, uint32_t value) {
    uint32_t index;

    for (index = 0U; index < 4U; ++index) {
        bytes[index] = (uint8_t)(value >> (index * 8U));
    }
}

static uint16_t read_u16_le(const uint8_t *bytes) {
    return (uint16_t)bytes[0] | ((uint16_t)bytes[1] << 8U);
}

static uint32_t read_u32_le(const uint8_t *bytes) {
    uint32_t value = 0U;
    uint32_t index;

    for (index = 0U; index < 4U; ++index) {
        value |= (uint32_t)bytes[index] << (index * 8U);
    }
    return value;
}

static bool bytes_nonzero(const uint8_t *bytes, size_t length) {
    uint8_t bits = 0U;
    for (size_t index = 0U; index < length; ++index) {
        bits |= bytes[index];
    }
    return bits != 0U;
}

static void encode_pin_header(uint8_t *bytes, uint8_t type, uint32_t sequence, size_t size) {
    bytes[0] = COMPANION_UART_SYNC_0;
    bytes[1] = COMPANION_UART_SYNC_1;
    bytes[2] = COMPANION_PROTOCOL_VERSION;
    bytes[3] = type;
    write_u32_le(bytes + 4U, sequence);
    write_u16_le(bytes + 8U, (uint16_t)(size - 14U));
}

static companion_uart_status_t decode_pin_header(const uint8_t *bytes, size_t length, uint8_t type,
                                                 size_t expected) {
    if (length != expected) {
        return COMPANION_UART_INVALID_LENGTH;
    }
    if (bytes[0] != COMPANION_UART_SYNC_0 || bytes[1] != COMPANION_UART_SYNC_1) {
        return COMPANION_UART_INVALID_SYNC;
    }
    if (bytes[2] != COMPANION_PROTOCOL_VERSION) {
        return COMPANION_UART_INVALID_VERSION;
    }
    if (bytes[3] != type) {
        return COMPANION_UART_INVALID_TYPE;
    }
    if (read_u16_le(bytes + 8U) != expected - 14U) {
        return COMPANION_UART_INVALID_LENGTH;
    }
    if (read_u32_le(bytes + expected - 4U) != crc32_bytes(bytes + 2U, expected - 6U)) {
        return COMPANION_UART_INVALID_CRC;
    }
    if (read_u32_le(bytes + 4U) == 0U ||
        !bytes_nonzero(bytes + 10U, COMPANION_UART_PIN_CHALLENGE_BYTES)) {
        return COMPANION_UART_INVALID_TYPE;
    }
    return COMPANION_UART_OK;
}

size_t companion_uart_encode_pin_verify(const companion_uart_pin_verify_frame_t *request,
                                        uint8_t *bytes, size_t capacity) {
    if (request == NULL || bytes == NULL || capacity < COMPANION_UART_PIN_VERIFY_FRAME_SIZE ||
        request->sequence == 0U || !bytes_nonzero(request->challenge, sizeof(request->challenge))) {
        return 0U;
    }
    for (size_t index = 0U; index < sizeof(request->pin); ++index) {
        if (request->pin[index] < '0' || request->pin[index] > '9') {
            return 0U;
        }
    }
    encode_pin_header(bytes, COMPANION_UART_FRAME_PIN_VERIFY, request->sequence,
                      COMPANION_UART_PIN_VERIFY_FRAME_SIZE);
    memcpy(bytes + 10U, request->challenge, sizeof(request->challenge));
    memcpy(bytes + 26U, request->pin, sizeof(request->pin));
    write_u32_le(bytes + 30U, crc32_bytes(bytes + 2U, 28U));
    return COMPANION_UART_PIN_VERIFY_FRAME_SIZE;
}

companion_uart_status_t
companion_uart_decode_pin_verify(const uint8_t *bytes, size_t length,
                                 companion_uart_pin_verify_frame_t *request) {
    if (bytes == NULL || request == NULL) {
        return COMPANION_UART_INVALID_ARGUMENT;
    }
    const companion_uart_status_t status = decode_pin_header(
        bytes, length, COMPANION_UART_FRAME_PIN_VERIFY, COMPANION_UART_PIN_VERIFY_FRAME_SIZE);
    if (status != COMPANION_UART_OK) {
        return status;
    }
    for (size_t index = 26U; index < 30U; ++index) {
        if (bytes[index] < '0' || bytes[index] > '9') {
            return COMPANION_UART_INVALID_TYPE;
        }
    }
    request->sequence = read_u32_le(bytes + 4U);
    memcpy(request->challenge, bytes + 10U, sizeof(request->challenge));
    memcpy(request->pin, bytes + 26U, sizeof(request->pin));
    return COMPANION_UART_OK;
}

size_t companion_uart_encode_pin_result(const companion_uart_pin_result_frame_t *result,
                                        uint8_t *bytes, size_t capacity) {
    if (result == NULL || bytes == NULL || capacity < COMPANION_UART_PIN_RESULT_FRAME_SIZE ||
        result->sequence == 0U || !bytes_nonzero(result->challenge, sizeof(result->challenge)) ||
        (unsigned)result->status >= COMPANION_UART_PIN_STATUS_COUNT ||
        ((result->status == COMPANION_UART_PIN_ACCEPTED) !=
         bytes_nonzero(result->identity_key, sizeof(result->identity_key)))) {
        return 0U;
    }
    encode_pin_header(bytes, COMPANION_UART_FRAME_PIN_RESULT, result->sequence,
                      COMPANION_UART_PIN_RESULT_FRAME_SIZE);
    memcpy(bytes + 10U, result->challenge, sizeof(result->challenge));
    memcpy(bytes + 26U, result->identity_key, sizeof(result->identity_key));
    bytes[58U] = (uint8_t)result->status;
    write_u32_le(bytes + 59U, crc32_bytes(bytes + 2U, 57U));
    return COMPANION_UART_PIN_RESULT_FRAME_SIZE;
}

companion_uart_status_t
companion_uart_decode_pin_result(const uint8_t *bytes, size_t length,
                                 companion_uart_pin_result_frame_t *result) {
    if (bytes == NULL || result == NULL) {
        return COMPANION_UART_INVALID_ARGUMENT;
    }
    const companion_uart_status_t status = decode_pin_header(
        bytes, length, COMPANION_UART_FRAME_PIN_RESULT, COMPANION_UART_PIN_RESULT_FRAME_SIZE);
    if (status != COMPANION_UART_OK) {
        return status;
    }
    if (bytes[58U] >= COMPANION_UART_PIN_STATUS_COUNT ||
        ((bytes[58U] == COMPANION_UART_PIN_ACCEPTED) != bytes_nonzero(bytes + 26U, 32U))) {
        return COMPANION_UART_INVALID_TYPE;
    }
    result->sequence = read_u32_le(bytes + 4U);
    memcpy(result->challenge, bytes + 10U, sizeof(result->challenge));
    memcpy(result->identity_key, bytes + 26U, sizeof(result->identity_key));
    result->status = (companion_uart_pin_status_t)bytes[58U];
    return COMPANION_UART_OK;
}

static bool intent_is_known(companion_intent_t intent) {
    return (intent >= COMPANION_INTENT_STOP) && (intent < COMPANION_INTENT_COUNT);
}

static bool movement_is_valid(const companion_uart_movement_frame_t *movement) {
    return movement != NULL && movement->sequence != 0U &&
           movement->direction < COMPANION_UART_MOVEMENT_COUNT && movement->phase_period_ms >= 1U &&
           movement->phase_period_ms <= 2000U && movement->step_height_deg <= 70U &&
           movement->stride_deg <= 70U;
}

static bool reason_is_known(companion_reason_t reason) {
    return (reason >= COMPANION_REASON_OK) && (reason <= COMPANION_REASON_SAFETY_REJECTED);
}

static bool affect_context_is_valid(const companion_uart_affect_context_frame_t *context) {
    return context != NULL && context->sequence != 0U && context->ttl_ms != 0U &&
           context->ttl_ms <= COMPANION_UART_AFFECT_CONTEXT_MAX_TTL_MS &&
           context->valence >= -1000 && context->valence <= 1000 && context->arousal <= 1000U &&
           context->confidence <= 1000U &&
           context->relationship_band >= COMPANION_UART_RELATIONSHIP_NEW &&
           context->relationship_band < COMPANION_UART_RELATIONSHIP_COUNT &&
           context->flags ==
               (COMPANION_UART_AFFECT_CONTEXT_VALID | COMPANION_UART_AFFECT_CONTEXT_FRESH);
}

static bool assistant_affect_is_valid(const companion_uart_assistant_affect_frame_t *affect) {
    if (affect == NULL || affect->sequence == 0U || affect->ttl_ms == 0U ||
        affect->ttl_ms > COMPANION_UART_ASSISTANT_AFFECT_MAX_TTL_MS ||
        affect->state < COMPANION_UART_ASSISTANT_STATE_IDLE ||
        affect->state >= COMPANION_UART_ASSISTANT_STATE_COUNT ||
        affect->emotion < COMPANION_UART_ASSISTANT_EMOTION_NONE ||
        affect->emotion >= COMPANION_UART_ASSISTANT_EMOTION_COUNT) {
        return false;
    }
    if (affect->state == COMPANION_UART_ASSISTANT_STATE_EMOTION) {
        return affect->emotion != COMPANION_UART_ASSISTANT_EMOTION_NONE;
    }
    return affect->emotion == COMPANION_UART_ASSISTANT_EMOTION_NONE;
}

static bool u5_telemetry_is_valid(const companion_uart_u5_telemetry_frame_t *telemetry) {
    if (telemetry == NULL || telemetry->sequence == 0U ||
        (telemetry->valid_flags & (uint16_t)~COMPANION_UART_U5_TELEMETRY_KNOWN_FLAGS) != 0U) {
        return false;
    }
    if ((telemetry->valid_flags & COMPANION_UART_U5_TELEMETRY_IMU_STABLE) != 0U &&
        (telemetry->valid_flags & COMPANION_UART_U5_TELEMETRY_IMU_VALID) == 0U) {
        return false;
    }
    if ((telemetry->valid_flags & COMPANION_UART_U5_TELEMETRY_ENVIRONMENT_VALID) != 0U &&
        (telemetry->temperature_centi_c < -4000 || telemetry->temperature_centi_c > 8500 ||
         telemetry->humidity_centipercent > 10000U)) {
        return false;
    }
    if ((telemetry->valid_flags & COMPANION_UART_U5_TELEMETRY_TOF_VALID) != 0U &&
        (telemetry->tof_distance_mm == 0U || telemetry->tof_distance_mm > 4000U)) {
        return false;
    }
    if ((telemetry->valid_flags & COMPANION_UART_U5_TELEMETRY_IMU_VALID) != 0U &&
        (telemetry->pitch_deg100 < -18000 || telemetry->pitch_deg100 > 18000 ||
         telemetry->roll_deg100 < -18000 || telemetry->roll_deg100 > 18000)) {
        return false;
    }
    if ((telemetry->valid_flags & COMPANION_UART_U5_TELEMETRY_POWER_VALID) != 0U &&
        telemetry->battery_per_mille > 1000U) {
        return false;
    }
    return ((telemetry->valid_flags & COMPANION_UART_U5_TELEMETRY_SAFETY_VALID) == 0U ||
            telemetry->safety_state <= 3U) &&
           ((telemetry->valid_flags & COMPANION_UART_U5_TELEMETRY_ESP12F_OBSERVED) != 0U ||
            !telemetry->esp12f_online);
}

size_t companion_uart_encode_intent(const companion_uart_frame_t *frame, uint8_t *bytes,
                                    size_t bytes_capacity) {
    uint32_t crc;

    if ((frame == NULL) || (bytes == NULL) || (bytes_capacity < COMPANION_UART_INTENT_FRAME_SIZE) ||
        (frame->type != COMPANION_UART_FRAME_INTENT) || !intent_is_known(frame->intent)) {
        return 0U;
    }

    bytes[0] = COMPANION_UART_SYNC_0;
    bytes[1] = COMPANION_UART_SYNC_1;
    bytes[COMPANION_UART_VERSION_OFFSET] = COMPANION_PROTOCOL_VERSION;
    bytes[COMPANION_UART_TYPE_OFFSET] = (uint8_t)COMPANION_UART_FRAME_INTENT;
    write_u32_le(&bytes[COMPANION_UART_SEQUENCE_OFFSET], frame->sequence);
    write_u16_le(&bytes[COMPANION_UART_LENGTH_OFFSET], COMPANION_UART_INTENT_PAYLOAD_SIZE);
    write_u32_le(&bytes[COMPANION_UART_DEADLINE_OFFSET], frame->deadline_ms);
    write_u32_le(&bytes[COMPANION_UART_REQUEST_ID_OFFSET], frame->request_id);
    bytes[COMPANION_UART_INTENT_OFFSET] = (uint8_t)frame->intent;
    crc = crc32_bytes(&bytes[COMPANION_UART_VERSION_OFFSET],
                      COMPANION_UART_CRC_OFFSET - COMPANION_UART_VERSION_OFFSET);
    write_u32_le(&bytes[COMPANION_UART_CRC_OFFSET], crc);
    return COMPANION_UART_INTENT_FRAME_SIZE;
}

size_t companion_uart_encode_movement(const companion_uart_movement_frame_t *movement,
                                      uint8_t *bytes, size_t bytes_capacity) {
    uint32_t crc;

    if (bytes == NULL || bytes_capacity < COMPANION_UART_MOVEMENT_FRAME_SIZE ||
        !movement_is_valid(movement)) {
        return 0U;
    }
    bytes[0] = COMPANION_UART_SYNC_0;
    bytes[1] = COMPANION_UART_SYNC_1;
    bytes[COMPANION_UART_VERSION_OFFSET] = COMPANION_PROTOCOL_VERSION;
    bytes[COMPANION_UART_TYPE_OFFSET] = (uint8_t)COMPANION_UART_FRAME_MOVEMENT;
    write_u32_le(&bytes[COMPANION_UART_SEQUENCE_OFFSET], movement->sequence);
    write_u16_le(&bytes[COMPANION_UART_LENGTH_OFFSET], COMPANION_UART_MOVEMENT_PAYLOAD_SIZE);
    write_u32_le(&bytes[COMPANION_UART_DEADLINE_OFFSET], movement->deadline_ms);
    write_u32_le(&bytes[COMPANION_UART_REQUEST_ID_OFFSET], movement->request_id);
    bytes[COMPANION_UART_MOVEMENT_DIRECTION_OFFSET] = (uint8_t)movement->direction;
    write_u16_le(&bytes[COMPANION_UART_MOVEMENT_PERIOD_OFFSET], movement->phase_period_ms);
    bytes[COMPANION_UART_MOVEMENT_HEIGHT_OFFSET] = movement->step_height_deg;
    bytes[COMPANION_UART_MOVEMENT_STRIDE_OFFSET] = movement->stride_deg;
    crc = crc32_bytes(&bytes[COMPANION_UART_VERSION_OFFSET],
                      COMPANION_UART_MOVEMENT_CRC_OFFSET - COMPANION_UART_VERSION_OFFSET);
    write_u32_le(&bytes[COMPANION_UART_MOVEMENT_CRC_OFFSET], crc);
    return COMPANION_UART_MOVEMENT_FRAME_SIZE;
}

size_t companion_uart_encode_heartbeat(uint32_t sequence, uint8_t *bytes, size_t bytes_capacity) {
    uint32_t crc;

    if ((bytes == NULL) || (bytes_capacity < COMPANION_UART_HEARTBEAT_FRAME_SIZE)) {
        return 0U;
    }

    bytes[0] = COMPANION_UART_SYNC_0;
    bytes[1] = COMPANION_UART_SYNC_1;
    bytes[COMPANION_UART_VERSION_OFFSET] = COMPANION_PROTOCOL_VERSION;
    bytes[COMPANION_UART_TYPE_OFFSET] = (uint8_t)COMPANION_UART_FRAME_HEARTBEAT;
    write_u32_le(&bytes[COMPANION_UART_SEQUENCE_OFFSET], sequence);
    write_u16_le(&bytes[COMPANION_UART_LENGTH_OFFSET], 0U);
    crc = crc32_bytes(&bytes[COMPANION_UART_VERSION_OFFSET],
                      COMPANION_UART_HEARTBEAT_CRC_OFFSET - COMPANION_UART_VERSION_OFFSET);
    write_u32_le(&bytes[COMPANION_UART_HEARTBEAT_CRC_OFFSET], crc);
    return COMPANION_UART_HEARTBEAT_FRAME_SIZE;
}

size_t companion_uart_encode_decision(const companion_uart_decision_frame_t *decision,
                                      uint8_t *bytes, size_t bytes_capacity) {
    uint32_t crc;

    if ((decision == NULL) || (bytes == NULL) ||
        (bytes_capacity < COMPANION_UART_DECISION_FRAME_SIZE) ||
        !reason_is_known(decision->reason)) {
        return 0U;
    }
    if (decision->accepted != (decision->reason == COMPANION_REASON_OK)) {
        return 0U;
    }

    bytes[0] = COMPANION_UART_SYNC_0;
    bytes[1] = COMPANION_UART_SYNC_1;
    bytes[COMPANION_UART_VERSION_OFFSET] = COMPANION_PROTOCOL_VERSION;
    bytes[COMPANION_UART_TYPE_OFFSET] = (uint8_t)COMPANION_UART_FRAME_DECISION;
    write_u32_le(&bytes[COMPANION_UART_SEQUENCE_OFFSET], decision->sequence);
    write_u16_le(&bytes[COMPANION_UART_LENGTH_OFFSET], 2U);
    write_u32_le(&bytes[COMPANION_UART_DECISION_REQUEST_ID_OFFSET], decision->request_id);
    bytes[COMPANION_UART_DECISION_VALUE_OFFSET] = decision->accepted
                                                      ? (uint8_t)COMPANION_DECISION_ACCEPTED
                                                      : (uint8_t)COMPANION_DECISION_REJECTED;
    bytes[COMPANION_UART_DECISION_REASON_OFFSET] = (uint8_t)decision->reason;
    crc = crc32_bytes(&bytes[COMPANION_UART_VERSION_OFFSET],
                      COMPANION_UART_DECISION_CRC_OFFSET - COMPANION_UART_VERSION_OFFSET);
    write_u32_le(&bytes[COMPANION_UART_DECISION_CRC_OFFSET], crc);
    return COMPANION_UART_DECISION_FRAME_SIZE;
}

size_t companion_uart_encode_affect_context(const companion_uart_affect_context_frame_t *context,
                                            uint8_t *bytes, size_t bytes_capacity) {
    uint32_t crc;

    if (bytes == NULL || bytes_capacity < COMPANION_UART_AFFECT_CONTEXT_FRAME_SIZE ||
        !affect_context_is_valid(context)) {
        return 0U;
    }
    bytes[0] = COMPANION_UART_SYNC_0;
    bytes[1] = COMPANION_UART_SYNC_1;
    bytes[COMPANION_UART_VERSION_OFFSET] = COMPANION_PROTOCOL_VERSION;
    bytes[COMPANION_UART_TYPE_OFFSET] = (uint8_t)COMPANION_UART_FRAME_AFFECT_CONTEXT;
    write_u32_le(&bytes[COMPANION_UART_SEQUENCE_OFFSET], context->sequence);
    write_u16_le(&bytes[COMPANION_UART_LENGTH_OFFSET], COMPANION_UART_AFFECT_CONTEXT_PAYLOAD_SIZE);
    write_u32_le(&bytes[COMPANION_UART_AFFECT_CONTEXT_OBSERVED_AT_OFFSET], context->observed_at_ms);
    write_u32_le(&bytes[COMPANION_UART_AFFECT_CONTEXT_TTL_OFFSET], context->ttl_ms);
    write_u16_le(&bytes[COMPANION_UART_AFFECT_CONTEXT_VALENCE_OFFSET], (uint16_t)context->valence);
    write_u16_le(&bytes[COMPANION_UART_AFFECT_CONTEXT_AROUSAL_OFFSET], context->arousal);
    write_u16_le(&bytes[COMPANION_UART_AFFECT_CONTEXT_CONFIDENCE_OFFSET], context->confidence);
    bytes[COMPANION_UART_AFFECT_CONTEXT_RELATIONSHIP_OFFSET] = (uint8_t)context->relationship_band;
    bytes[COMPANION_UART_AFFECT_CONTEXT_FLAGS_OFFSET] = context->flags;
    crc = crc32_bytes(&bytes[COMPANION_UART_VERSION_OFFSET],
                      COMPANION_UART_AFFECT_CONTEXT_CRC_OFFSET - COMPANION_UART_VERSION_OFFSET);
    write_u32_le(&bytes[COMPANION_UART_AFFECT_CONTEXT_CRC_OFFSET], crc);
    return COMPANION_UART_AFFECT_CONTEXT_FRAME_SIZE;
}

size_t companion_uart_encode_assistant_affect(const companion_uart_assistant_affect_frame_t *affect,
                                              uint8_t *bytes, size_t bytes_capacity) {
    uint32_t crc;

    if (bytes == NULL || bytes_capacity < COMPANION_UART_ASSISTANT_AFFECT_FRAME_SIZE ||
        !assistant_affect_is_valid(affect)) {
        return 0U;
    }
    bytes[0] = COMPANION_UART_SYNC_0;
    bytes[1] = COMPANION_UART_SYNC_1;
    bytes[COMPANION_UART_VERSION_OFFSET] = COMPANION_PROTOCOL_VERSION;
    bytes[COMPANION_UART_TYPE_OFFSET] = (uint8_t)COMPANION_UART_FRAME_ASSISTANT_AFFECT;
    write_u32_le(&bytes[COMPANION_UART_SEQUENCE_OFFSET], affect->sequence);
    write_u16_le(&bytes[COMPANION_UART_LENGTH_OFFSET],
                 COMPANION_UART_ASSISTANT_AFFECT_PAYLOAD_SIZE);
    write_u32_le(&bytes[COMPANION_UART_ASSISTANT_AFFECT_TTL_OFFSET], affect->ttl_ms);
    bytes[COMPANION_UART_ASSISTANT_AFFECT_STATE_OFFSET] = (uint8_t)affect->state;
    bytes[COMPANION_UART_ASSISTANT_AFFECT_EMOTION_OFFSET] = (uint8_t)affect->emotion;
    crc = crc32_bytes(&bytes[COMPANION_UART_VERSION_OFFSET],
                      COMPANION_UART_ASSISTANT_AFFECT_CRC_OFFSET - COMPANION_UART_VERSION_OFFSET);
    write_u32_le(&bytes[COMPANION_UART_ASSISTANT_AFFECT_CRC_OFFSET], crc);
    return COMPANION_UART_ASSISTANT_AFFECT_FRAME_SIZE;
}

companion_uart_status_t companion_uart_decode_heartbeat(const uint8_t *bytes, size_t bytes_length,
                                                        uint32_t *sequence) {
    uint32_t expected_crc;

    if ((bytes == NULL) || (sequence == NULL)) {
        return COMPANION_UART_INVALID_ARGUMENT;
    }
    if (bytes_length != COMPANION_UART_HEARTBEAT_FRAME_SIZE) {
        return COMPANION_UART_INVALID_LENGTH;
    }
    if ((bytes[0] != COMPANION_UART_SYNC_0) || (bytes[1] != COMPANION_UART_SYNC_1)) {
        return COMPANION_UART_INVALID_SYNC;
    }
    if (bytes[COMPANION_UART_VERSION_OFFSET] != COMPANION_PROTOCOL_VERSION) {
        return COMPANION_UART_INVALID_VERSION;
    }
    if (bytes[COMPANION_UART_TYPE_OFFSET] != (uint8_t)COMPANION_UART_FRAME_HEARTBEAT) {
        return COMPANION_UART_INVALID_TYPE;
    }
    if (read_u16_le(&bytes[COMPANION_UART_LENGTH_OFFSET]) != 0U) {
        return COMPANION_UART_INVALID_LENGTH;
    }
    expected_crc = crc32_bytes(&bytes[COMPANION_UART_VERSION_OFFSET],
                               COMPANION_UART_HEARTBEAT_CRC_OFFSET - COMPANION_UART_VERSION_OFFSET);
    if (read_u32_le(&bytes[COMPANION_UART_HEARTBEAT_CRC_OFFSET]) != expected_crc) {
        return COMPANION_UART_INVALID_CRC;
    }

    *sequence = read_u32_le(&bytes[COMPANION_UART_SEQUENCE_OFFSET]);
    return COMPANION_UART_OK;
}

companion_uart_status_t companion_uart_decode_intent(const uint8_t *bytes, size_t bytes_length,
                                                     companion_uart_frame_t *frame) {
    companion_intent_t intent;
    uint32_t expected_crc;

    if ((bytes == NULL) || (frame == NULL)) {
        return COMPANION_UART_INVALID_ARGUMENT;
    }
    if (bytes_length != COMPANION_UART_INTENT_FRAME_SIZE) {
        return COMPANION_UART_INVALID_LENGTH;
    }
    if ((bytes[0] != COMPANION_UART_SYNC_0) || (bytes[1] != COMPANION_UART_SYNC_1)) {
        return COMPANION_UART_INVALID_SYNC;
    }
    if (bytes[COMPANION_UART_VERSION_OFFSET] != COMPANION_PROTOCOL_VERSION) {
        return COMPANION_UART_INVALID_VERSION;
    }
    if (bytes[COMPANION_UART_TYPE_OFFSET] != (uint8_t)COMPANION_UART_FRAME_INTENT) {
        return COMPANION_UART_INVALID_TYPE;
    }
    if (read_u16_le(&bytes[COMPANION_UART_LENGTH_OFFSET]) != COMPANION_UART_INTENT_PAYLOAD_SIZE) {
        return COMPANION_UART_INVALID_LENGTH;
    }
    expected_crc = crc32_bytes(&bytes[COMPANION_UART_VERSION_OFFSET],
                               COMPANION_UART_CRC_OFFSET - COMPANION_UART_VERSION_OFFSET);
    if (read_u32_le(&bytes[COMPANION_UART_CRC_OFFSET]) != expected_crc) {
        return COMPANION_UART_INVALID_CRC;
    }
    intent = (companion_intent_t)bytes[COMPANION_UART_INTENT_OFFSET];
    if (!intent_is_known(intent)) {
        return COMPANION_UART_INVALID_INTENT;
    }

    frame->type = COMPANION_UART_FRAME_INTENT;
    frame->sequence = read_u32_le(&bytes[COMPANION_UART_SEQUENCE_OFFSET]);
    frame->deadline_ms = read_u32_le(&bytes[COMPANION_UART_DEADLINE_OFFSET]);
    frame->request_id = read_u32_le(&bytes[COMPANION_UART_REQUEST_ID_OFFSET]);
    frame->intent = intent;
    return COMPANION_UART_OK;
}

companion_uart_status_t companion_uart_decode_movement(const uint8_t *bytes, size_t bytes_length,
                                                       companion_uart_movement_frame_t *movement) {
    uint32_t expected_crc;
    companion_uart_movement_frame_t decoded;

    if (bytes == NULL || movement == NULL) {
        return COMPANION_UART_INVALID_ARGUMENT;
    }
    if (bytes_length != COMPANION_UART_MOVEMENT_FRAME_SIZE) {
        return COMPANION_UART_INVALID_LENGTH;
    }
    if (bytes[0] != COMPANION_UART_SYNC_0 || bytes[1] != COMPANION_UART_SYNC_1) {
        return COMPANION_UART_INVALID_SYNC;
    }
    if (bytes[COMPANION_UART_VERSION_OFFSET] != COMPANION_PROTOCOL_VERSION) {
        return COMPANION_UART_INVALID_VERSION;
    }
    if (bytes[COMPANION_UART_TYPE_OFFSET] != (uint8_t)COMPANION_UART_FRAME_MOVEMENT) {
        return COMPANION_UART_INVALID_TYPE;
    }
    if (read_u16_le(&bytes[COMPANION_UART_LENGTH_OFFSET]) != COMPANION_UART_MOVEMENT_PAYLOAD_SIZE) {
        return COMPANION_UART_INVALID_LENGTH;
    }
    expected_crc = crc32_bytes(&bytes[COMPANION_UART_VERSION_OFFSET],
                               COMPANION_UART_MOVEMENT_CRC_OFFSET - COMPANION_UART_VERSION_OFFSET);
    if (read_u32_le(&bytes[COMPANION_UART_MOVEMENT_CRC_OFFSET]) != expected_crc) {
        return COMPANION_UART_INVALID_CRC;
    }
    decoded = (companion_uart_movement_frame_t){
        .sequence = read_u32_le(&bytes[COMPANION_UART_SEQUENCE_OFFSET]),
        .deadline_ms = read_u32_le(&bytes[COMPANION_UART_DEADLINE_OFFSET]),
        .request_id = read_u32_le(&bytes[COMPANION_UART_REQUEST_ID_OFFSET]),
        .direction =
            (companion_uart_movement_direction_t)bytes[COMPANION_UART_MOVEMENT_DIRECTION_OFFSET],
        .phase_period_ms = read_u16_le(&bytes[COMPANION_UART_MOVEMENT_PERIOD_OFFSET]),
        .step_height_deg = bytes[COMPANION_UART_MOVEMENT_HEIGHT_OFFSET],
        .stride_deg = bytes[COMPANION_UART_MOVEMENT_STRIDE_OFFSET],
    };
    if (!movement_is_valid(&decoded)) {
        return COMPANION_UART_INVALID_TYPE;
    }
    *movement = decoded;
    return COMPANION_UART_OK;
}

companion_uart_status_t companion_uart_decode_decision(const uint8_t *bytes, size_t bytes_length,
                                                       companion_uart_decision_frame_t *decision) {
    uint32_t expected_crc;
    companion_reason_t reason;
    bool accepted;

    if ((bytes == NULL) || (decision == NULL)) {
        return COMPANION_UART_INVALID_ARGUMENT;
    }
    if (bytes_length != COMPANION_UART_DECISION_FRAME_SIZE) {
        return COMPANION_UART_INVALID_LENGTH;
    }
    if ((bytes[0] != COMPANION_UART_SYNC_0) || (bytes[1] != COMPANION_UART_SYNC_1)) {
        return COMPANION_UART_INVALID_SYNC;
    }
    if (bytes[COMPANION_UART_VERSION_OFFSET] != COMPANION_PROTOCOL_VERSION) {
        return COMPANION_UART_INVALID_VERSION;
    }
    if (bytes[COMPANION_UART_TYPE_OFFSET] != (uint8_t)COMPANION_UART_FRAME_DECISION) {
        return COMPANION_UART_INVALID_TYPE;
    }
    if (read_u16_le(&bytes[COMPANION_UART_LENGTH_OFFSET]) != 2U) {
        return COMPANION_UART_INVALID_LENGTH;
    }
    expected_crc = crc32_bytes(&bytes[COMPANION_UART_VERSION_OFFSET],
                               COMPANION_UART_DECISION_CRC_OFFSET - COMPANION_UART_VERSION_OFFSET);
    if (read_u32_le(&bytes[COMPANION_UART_DECISION_CRC_OFFSET]) != expected_crc) {
        return COMPANION_UART_INVALID_CRC;
    }
    if ((bytes[COMPANION_UART_DECISION_VALUE_OFFSET] != (uint8_t)COMPANION_DECISION_ACCEPTED) &&
        (bytes[COMPANION_UART_DECISION_VALUE_OFFSET] != (uint8_t)COMPANION_DECISION_REJECTED)) {
        return COMPANION_UART_INVALID_TYPE;
    }
    accepted = bytes[COMPANION_UART_DECISION_VALUE_OFFSET] == (uint8_t)COMPANION_DECISION_ACCEPTED;
    reason = (companion_reason_t)bytes[COMPANION_UART_DECISION_REASON_OFFSET];
    if (!reason_is_known(reason) || (accepted != (reason == COMPANION_REASON_OK))) {
        return COMPANION_UART_INVALID_TYPE;
    }

    decision->sequence = read_u32_le(&bytes[COMPANION_UART_SEQUENCE_OFFSET]);
    decision->request_id = read_u32_le(&bytes[COMPANION_UART_DECISION_REQUEST_ID_OFFSET]);
    decision->accepted = accepted;
    decision->reason = reason;
    return COMPANION_UART_OK;
}

companion_uart_status_t
companion_uart_decode_affect_context(const uint8_t *bytes, size_t bytes_length,
                                     companion_uart_affect_context_frame_t *context) {
    companion_uart_affect_context_frame_t decoded;
    uint32_t expected_crc;

    if (bytes == NULL || context == NULL) {
        return COMPANION_UART_INVALID_ARGUMENT;
    }
    if (bytes_length != COMPANION_UART_AFFECT_CONTEXT_FRAME_SIZE) {
        return COMPANION_UART_INVALID_LENGTH;
    }
    if (bytes[0] != COMPANION_UART_SYNC_0 || bytes[1] != COMPANION_UART_SYNC_1) {
        return COMPANION_UART_INVALID_SYNC;
    }
    if (bytes[COMPANION_UART_VERSION_OFFSET] != COMPANION_PROTOCOL_VERSION) {
        return COMPANION_UART_INVALID_VERSION;
    }
    if (bytes[COMPANION_UART_TYPE_OFFSET] != (uint8_t)COMPANION_UART_FRAME_AFFECT_CONTEXT) {
        return COMPANION_UART_INVALID_TYPE;
    }
    if (read_u16_le(&bytes[COMPANION_UART_LENGTH_OFFSET]) !=
        COMPANION_UART_AFFECT_CONTEXT_PAYLOAD_SIZE) {
        return COMPANION_UART_INVALID_LENGTH;
    }
    expected_crc =
        crc32_bytes(&bytes[COMPANION_UART_VERSION_OFFSET],
                    COMPANION_UART_AFFECT_CONTEXT_CRC_OFFSET - COMPANION_UART_VERSION_OFFSET);
    if (read_u32_le(&bytes[COMPANION_UART_AFFECT_CONTEXT_CRC_OFFSET]) != expected_crc) {
        return COMPANION_UART_INVALID_CRC;
    }
    decoded = (companion_uart_affect_context_frame_t){
        .sequence = read_u32_le(&bytes[COMPANION_UART_SEQUENCE_OFFSET]),
        .observed_at_ms = read_u32_le(&bytes[COMPANION_UART_AFFECT_CONTEXT_OBSERVED_AT_OFFSET]),
        .ttl_ms = read_u32_le(&bytes[COMPANION_UART_AFFECT_CONTEXT_TTL_OFFSET]),
        .valence = (int16_t)read_u16_le(&bytes[COMPANION_UART_AFFECT_CONTEXT_VALENCE_OFFSET]),
        .arousal = read_u16_le(&bytes[COMPANION_UART_AFFECT_CONTEXT_AROUSAL_OFFSET]),
        .confidence = read_u16_le(&bytes[COMPANION_UART_AFFECT_CONTEXT_CONFIDENCE_OFFSET]),
        .relationship_band = (companion_uart_relationship_band_t)
            bytes[COMPANION_UART_AFFECT_CONTEXT_RELATIONSHIP_OFFSET],
        .flags = bytes[COMPANION_UART_AFFECT_CONTEXT_FLAGS_OFFSET],
    };
    if (!affect_context_is_valid(&decoded)) {
        return COMPANION_UART_INVALID_TYPE;
    }
    *context = decoded;
    return COMPANION_UART_OK;
}

companion_uart_status_t
companion_uart_decode_assistant_affect(const uint8_t *bytes, size_t bytes_length,
                                       companion_uart_assistant_affect_frame_t *affect) {
    companion_uart_assistant_affect_frame_t decoded;
    uint32_t expected_crc;

    if (bytes == NULL || affect == NULL) {
        return COMPANION_UART_INVALID_ARGUMENT;
    }
    if (bytes_length != COMPANION_UART_ASSISTANT_AFFECT_FRAME_SIZE) {
        return COMPANION_UART_INVALID_LENGTH;
    }
    if (bytes[0] != COMPANION_UART_SYNC_0 || bytes[1] != COMPANION_UART_SYNC_1) {
        return COMPANION_UART_INVALID_SYNC;
    }
    if (bytes[COMPANION_UART_VERSION_OFFSET] != COMPANION_PROTOCOL_VERSION) {
        return COMPANION_UART_INVALID_VERSION;
    }
    if (bytes[COMPANION_UART_TYPE_OFFSET] != (uint8_t)COMPANION_UART_FRAME_ASSISTANT_AFFECT) {
        return COMPANION_UART_INVALID_TYPE;
    }
    if (read_u16_le(&bytes[COMPANION_UART_LENGTH_OFFSET]) !=
        COMPANION_UART_ASSISTANT_AFFECT_PAYLOAD_SIZE) {
        return COMPANION_UART_INVALID_LENGTH;
    }
    expected_crc =
        crc32_bytes(&bytes[COMPANION_UART_VERSION_OFFSET],
                    COMPANION_UART_ASSISTANT_AFFECT_CRC_OFFSET - COMPANION_UART_VERSION_OFFSET);
    if (read_u32_le(&bytes[COMPANION_UART_ASSISTANT_AFFECT_CRC_OFFSET]) != expected_crc) {
        return COMPANION_UART_INVALID_CRC;
    }
    decoded = (companion_uart_assistant_affect_frame_t){
        .sequence = read_u32_le(&bytes[COMPANION_UART_SEQUENCE_OFFSET]),
        .ttl_ms = read_u32_le(&bytes[COMPANION_UART_ASSISTANT_AFFECT_TTL_OFFSET]),
        .state =
            (companion_uart_assistant_state_t)bytes[COMPANION_UART_ASSISTANT_AFFECT_STATE_OFFSET],
        .emotion = (companion_uart_assistant_emotion_t)
            bytes[COMPANION_UART_ASSISTANT_AFFECT_EMOTION_OFFSET],
    };
    if (!assistant_affect_is_valid(&decoded)) {
        return COMPANION_UART_INVALID_TYPE;
    }
    *affect = decoded;
    return COMPANION_UART_OK;
}

size_t companion_uart_encode_u5_telemetry(const companion_uart_u5_telemetry_frame_t *telemetry,
                                          uint8_t *bytes, size_t bytes_capacity) {
    if (bytes == NULL || bytes_capacity < COMPANION_UART_U5_TELEMETRY_FRAME_SIZE ||
        !u5_telemetry_is_valid(telemetry)) {
        return 0U;
    }
    bytes[0] = COMPANION_UART_SYNC_0;
    bytes[1] = COMPANION_UART_SYNC_1;
    bytes[COMPANION_UART_VERSION_OFFSET] = COMPANION_PROTOCOL_VERSION;
    bytes[COMPANION_UART_TYPE_OFFSET] = (uint8_t)COMPANION_UART_FRAME_U5_TELEMETRY;
    write_u32_le(&bytes[COMPANION_UART_SEQUENCE_OFFSET], telemetry->sequence);
    write_u16_le(&bytes[COMPANION_UART_LENGTH_OFFSET], COMPANION_UART_U5_TELEMETRY_PAYLOAD_SIZE);
    write_u16_le(&bytes[COMPANION_UART_U5_TELEMETRY_FLAGS_OFFSET], telemetry->valid_flags);
    write_u16_le(&bytes[COMPANION_UART_U5_TELEMETRY_TEMPERATURE_OFFSET],
                 (uint16_t)telemetry->temperature_centi_c);
    write_u16_le(&bytes[COMPANION_UART_U5_TELEMETRY_HUMIDITY_OFFSET],
                 telemetry->humidity_centipercent);
    write_u16_le(&bytes[COMPANION_UART_U5_TELEMETRY_TOF_OFFSET], telemetry->tof_distance_mm);
    write_u16_le(&bytes[COMPANION_UART_U5_TELEMETRY_PITCH_OFFSET],
                 (uint16_t)telemetry->pitch_deg100);
    write_u16_le(&bytes[COMPANION_UART_U5_TELEMETRY_ROLL_OFFSET], (uint16_t)telemetry->roll_deg100);
    write_u16_le(&bytes[COMPANION_UART_U5_TELEMETRY_BATTERY_OFFSET], telemetry->battery_per_mille);
    bytes[COMPANION_UART_U5_TELEMETRY_SAFETY_OFFSET] = telemetry->safety_state;
    bytes[COMPANION_UART_U5_TELEMETRY_EXTERNAL_POWER_OFFSET] =
        telemetry->external_power_present ? 1U : 0U;
    bytes[COMPANION_UART_U5_TELEMETRY_ESP12F_OFFSET] = telemetry->esp12f_online ? 1U : 0U;
    write_u32_le(
        &bytes[COMPANION_UART_U5_TELEMETRY_CRC_OFFSET],
        crc32_bytes(&bytes[COMPANION_UART_VERSION_OFFSET],
                    COMPANION_UART_U5_TELEMETRY_CRC_OFFSET - COMPANION_UART_VERSION_OFFSET));
    return COMPANION_UART_U5_TELEMETRY_FRAME_SIZE;
}

companion_uart_status_t
companion_uart_decode_u5_telemetry(const uint8_t *bytes, size_t bytes_length,
                                   companion_uart_u5_telemetry_frame_t *telemetry) {
    companion_uart_u5_telemetry_frame_t decoded;
    uint32_t expected_crc;

    if (bytes == NULL || telemetry == NULL) {
        return COMPANION_UART_INVALID_ARGUMENT;
    }
    if (bytes_length != COMPANION_UART_U5_TELEMETRY_FRAME_SIZE) {
        return COMPANION_UART_INVALID_LENGTH;
    }
    if (bytes[0] != COMPANION_UART_SYNC_0 || bytes[1] != COMPANION_UART_SYNC_1) {
        return COMPANION_UART_INVALID_SYNC;
    }
    if (bytes[COMPANION_UART_VERSION_OFFSET] != COMPANION_PROTOCOL_VERSION) {
        return COMPANION_UART_INVALID_VERSION;
    }
    if (bytes[COMPANION_UART_TYPE_OFFSET] != (uint8_t)COMPANION_UART_FRAME_U5_TELEMETRY) {
        return COMPANION_UART_INVALID_TYPE;
    }
    if (read_u16_le(&bytes[COMPANION_UART_LENGTH_OFFSET]) !=
        COMPANION_UART_U5_TELEMETRY_PAYLOAD_SIZE) {
        return COMPANION_UART_INVALID_LENGTH;
    }
    expected_crc =
        crc32_bytes(&bytes[COMPANION_UART_VERSION_OFFSET],
                    COMPANION_UART_U5_TELEMETRY_CRC_OFFSET - COMPANION_UART_VERSION_OFFSET);
    if (read_u32_le(&bytes[COMPANION_UART_U5_TELEMETRY_CRC_OFFSET]) != expected_crc) {
        return COMPANION_UART_INVALID_CRC;
    }
    if (bytes[COMPANION_UART_U5_TELEMETRY_EXTERNAL_POWER_OFFSET] > 1U ||
        bytes[COMPANION_UART_U5_TELEMETRY_ESP12F_OFFSET] > 1U) {
        return COMPANION_UART_INVALID_TYPE;
    }
    decoded = (companion_uart_u5_telemetry_frame_t){
        .sequence = read_u32_le(&bytes[COMPANION_UART_SEQUENCE_OFFSET]),
        .valid_flags = read_u16_le(&bytes[COMPANION_UART_U5_TELEMETRY_FLAGS_OFFSET]),
        .temperature_centi_c =
            (int16_t)read_u16_le(&bytes[COMPANION_UART_U5_TELEMETRY_TEMPERATURE_OFFSET]),
        .humidity_centipercent = read_u16_le(&bytes[COMPANION_UART_U5_TELEMETRY_HUMIDITY_OFFSET]),
        .tof_distance_mm = read_u16_le(&bytes[COMPANION_UART_U5_TELEMETRY_TOF_OFFSET]),
        .pitch_deg100 = (int16_t)read_u16_le(&bytes[COMPANION_UART_U5_TELEMETRY_PITCH_OFFSET]),
        .roll_deg100 = (int16_t)read_u16_le(&bytes[COMPANION_UART_U5_TELEMETRY_ROLL_OFFSET]),
        .battery_per_mille = read_u16_le(&bytes[COMPANION_UART_U5_TELEMETRY_BATTERY_OFFSET]),
        .safety_state = bytes[COMPANION_UART_U5_TELEMETRY_SAFETY_OFFSET],
        .external_power_present = bytes[COMPANION_UART_U5_TELEMETRY_EXTERNAL_POWER_OFFSET] != 0U,
        .esp12f_online = bytes[COMPANION_UART_U5_TELEMETRY_ESP12F_OFFSET] != 0U,
    };
    if (!u5_telemetry_is_valid(&decoded)) {
        return COMPANION_UART_INVALID_TYPE;
    }
    *telemetry = decoded;
    return COMPANION_UART_OK;
}

size_t companion_uart_encode_owner_provision(const companion_uart_owner_provision_frame_t *request,
                                             uint8_t *bytes, size_t bytes_capacity) {
    uint8_t key_bits = 0U;

    if (request == NULL || bytes == NULL ||
        bytes_capacity < COMPANION_UART_OWNER_PROVISION_FRAME_SIZE || request->sequence == 0U ||
        request->display_name_length == 0U ||
        request->display_name_length > COMPANION_UART_OWNER_PROVISION_NAME_BYTES ||
        !companion_profile_name_utf8_valid(request->display_name, request->display_name_length)) {
        return 0U;
    }
    for (size_t index = 0U; index < sizeof(request->identity_key); ++index) {
        key_bits |= request->identity_key[index];
    }
    if (key_bits == 0U) {
        return 0U;
    }
    bytes[0] = COMPANION_UART_SYNC_0;
    bytes[1] = COMPANION_UART_SYNC_1;
    bytes[COMPANION_UART_VERSION_OFFSET] = COMPANION_PROTOCOL_VERSION;
    bytes[COMPANION_UART_TYPE_OFFSET] = (uint8_t)COMPANION_UART_FRAME_OWNER_PROVISION;
    write_u32_le(&bytes[COMPANION_UART_SEQUENCE_OFFSET], request->sequence);
    write_u16_le(&bytes[COMPANION_UART_LENGTH_OFFSET], COMPANION_UART_OWNER_PROVISION_PAYLOAD_SIZE);
    (void)memcpy(&bytes[10U], request->identity_key, sizeof(request->identity_key));
    bytes[COMPANION_UART_OWNER_PROVISION_NAME_LENGTH_OFFSET] = request->display_name_length;
    (void)memset(&bytes[COMPANION_UART_OWNER_PROVISION_NAME_OFFSET], 0,
                 COMPANION_UART_OWNER_PROVISION_NAME_BYTES);
    (void)memcpy(&bytes[COMPANION_UART_OWNER_PROVISION_NAME_OFFSET], request->display_name,
                 request->display_name_length);
    write_u32_le(
        &bytes[COMPANION_UART_OWNER_PROVISION_CRC_OFFSET],
        crc32_bytes(&bytes[COMPANION_UART_VERSION_OFFSET],
                    COMPANION_UART_OWNER_PROVISION_CRC_OFFSET - COMPANION_UART_VERSION_OFFSET));
    return COMPANION_UART_OWNER_PROVISION_FRAME_SIZE;
}

companion_uart_status_t
companion_uart_decode_owner_provision(const uint8_t *bytes, size_t bytes_length,
                                      companion_uart_owner_provision_frame_t *request) {
    companion_uart_owner_provision_frame_t decoded = {0};
    uint8_t key_bits = 0U;
    uint32_t expected_crc;

    if (bytes == NULL || request == NULL) {
        return COMPANION_UART_INVALID_ARGUMENT;
    }
    if (bytes_length != COMPANION_UART_OWNER_PROVISION_FRAME_SIZE) {
        return COMPANION_UART_INVALID_LENGTH;
    }
    if (bytes[0] != COMPANION_UART_SYNC_0 || bytes[1] != COMPANION_UART_SYNC_1) {
        return COMPANION_UART_INVALID_SYNC;
    }
    if (bytes[COMPANION_UART_VERSION_OFFSET] != COMPANION_PROTOCOL_VERSION) {
        return COMPANION_UART_INVALID_VERSION;
    }
    if (bytes[COMPANION_UART_TYPE_OFFSET] != (uint8_t)COMPANION_UART_FRAME_OWNER_PROVISION) {
        return COMPANION_UART_INVALID_TYPE;
    }
    if (read_u16_le(&bytes[COMPANION_UART_LENGTH_OFFSET]) !=
        COMPANION_UART_OWNER_PROVISION_PAYLOAD_SIZE) {
        return COMPANION_UART_INVALID_LENGTH;
    }
    expected_crc =
        crc32_bytes(&bytes[COMPANION_UART_VERSION_OFFSET],
                    COMPANION_UART_OWNER_PROVISION_CRC_OFFSET - COMPANION_UART_VERSION_OFFSET);
    if (read_u32_le(&bytes[COMPANION_UART_OWNER_PROVISION_CRC_OFFSET]) != expected_crc) {
        return COMPANION_UART_INVALID_CRC;
    }
    decoded.sequence = read_u32_le(&bytes[COMPANION_UART_SEQUENCE_OFFSET]);
    decoded.display_name_length = bytes[COMPANION_UART_OWNER_PROVISION_NAME_LENGTH_OFFSET];
    if (decoded.sequence == 0U || decoded.display_name_length == 0U ||
        decoded.display_name_length > COMPANION_UART_OWNER_PROVISION_NAME_BYTES) {
        return COMPANION_UART_INVALID_LENGTH;
    }
    (void)memcpy(decoded.identity_key, &bytes[10U], sizeof(decoded.identity_key));
    (void)memcpy(decoded.display_name, &bytes[COMPANION_UART_OWNER_PROVISION_NAME_OFFSET],
                 sizeof(decoded.display_name));
    for (size_t index = 0U; index < sizeof(decoded.identity_key); ++index) {
        key_bits |= decoded.identity_key[index];
    }
    if (key_bits == 0U ||
        !companion_profile_name_utf8_valid(decoded.display_name, decoded.display_name_length)) {
        return COMPANION_UART_INVALID_TYPE;
    }
    for (size_t index = decoded.display_name_length;
         index < COMPANION_UART_OWNER_PROVISION_NAME_BYTES; ++index) {
        if (decoded.display_name[index] != 0U) {
            return COMPANION_UART_INVALID_LENGTH;
        }
    }
    *request = decoded;
    return COMPANION_UART_OK;
}

size_t companion_uart_encode_owner_result(const companion_uart_owner_result_frame_t *result,
                                          uint8_t *bytes, size_t bytes_capacity) {
    if (result == NULL || bytes == NULL ||
        bytes_capacity < COMPANION_UART_OWNER_RESULT_FRAME_SIZE || result->sequence == 0U ||
        (result->state != COMPANION_UART_OWNER_RESULT_ACCEPTED &&
         result->state != COMPANION_UART_OWNER_RESULT_REJECTED) ||
        result->reason < COMPANION_UART_OWNER_REASON_OK ||
        result->reason > COMPANION_UART_OWNER_REASON_CONFLICT ||
        ((result->state == COMPANION_UART_OWNER_RESULT_ACCEPTED) !=
         (result->reason == COMPANION_UART_OWNER_REASON_OK))) {
        return 0U;
    }
    bytes[0] = COMPANION_UART_SYNC_0;
    bytes[1] = COMPANION_UART_SYNC_1;
    bytes[COMPANION_UART_VERSION_OFFSET] = COMPANION_PROTOCOL_VERSION;
    bytes[COMPANION_UART_TYPE_OFFSET] = (uint8_t)COMPANION_UART_FRAME_OWNER_RESULT;
    write_u32_le(&bytes[COMPANION_UART_SEQUENCE_OFFSET], result->sequence);
    write_u16_le(&bytes[COMPANION_UART_LENGTH_OFFSET], COMPANION_UART_OWNER_RESULT_PAYLOAD_SIZE);
    bytes[COMPANION_UART_OWNER_RESULT_STATE_OFFSET] = (uint8_t)result->state;
    bytes[COMPANION_UART_OWNER_RESULT_REASON_OFFSET] = (uint8_t)result->reason;
    write_u32_le(
        &bytes[COMPANION_UART_OWNER_RESULT_CRC_OFFSET],
        crc32_bytes(&bytes[COMPANION_UART_VERSION_OFFSET],
                    COMPANION_UART_OWNER_RESULT_CRC_OFFSET - COMPANION_UART_VERSION_OFFSET));
    return COMPANION_UART_OWNER_RESULT_FRAME_SIZE;
}

companion_uart_status_t
companion_uart_decode_owner_result(const uint8_t *bytes, size_t bytes_length,
                                   companion_uart_owner_result_frame_t *result) {
    companion_uart_owner_result_frame_t decoded;
    uint32_t expected_crc;

    if (bytes == NULL || result == NULL) {
        return COMPANION_UART_INVALID_ARGUMENT;
    }
    if (bytes_length != COMPANION_UART_OWNER_RESULT_FRAME_SIZE) {
        return COMPANION_UART_INVALID_LENGTH;
    }
    if (bytes[0] != COMPANION_UART_SYNC_0 || bytes[1] != COMPANION_UART_SYNC_1) {
        return COMPANION_UART_INVALID_SYNC;
    }
    if (bytes[COMPANION_UART_VERSION_OFFSET] != COMPANION_PROTOCOL_VERSION) {
        return COMPANION_UART_INVALID_VERSION;
    }
    if (bytes[COMPANION_UART_TYPE_OFFSET] != (uint8_t)COMPANION_UART_FRAME_OWNER_RESULT) {
        return COMPANION_UART_INVALID_TYPE;
    }
    if (read_u16_le(&bytes[COMPANION_UART_LENGTH_OFFSET]) !=
        COMPANION_UART_OWNER_RESULT_PAYLOAD_SIZE) {
        return COMPANION_UART_INVALID_LENGTH;
    }
    expected_crc =
        crc32_bytes(&bytes[COMPANION_UART_VERSION_OFFSET],
                    COMPANION_UART_OWNER_RESULT_CRC_OFFSET - COMPANION_UART_VERSION_OFFSET);
    if (read_u32_le(&bytes[COMPANION_UART_OWNER_RESULT_CRC_OFFSET]) != expected_crc) {
        return COMPANION_UART_INVALID_CRC;
    }
    decoded = (companion_uart_owner_result_frame_t){
        .sequence = read_u32_le(&bytes[COMPANION_UART_SEQUENCE_OFFSET]),
        .state =
            (companion_uart_owner_result_state_t)bytes[COMPANION_UART_OWNER_RESULT_STATE_OFFSET],
        .reason =
            (companion_uart_owner_result_reason_t)bytes[COMPANION_UART_OWNER_RESULT_REASON_OFFSET],
    };
    if (decoded.sequence == 0U ||
        (decoded.state != COMPANION_UART_OWNER_RESULT_ACCEPTED &&
         decoded.state != COMPANION_UART_OWNER_RESULT_REJECTED) ||
        decoded.reason > COMPANION_UART_OWNER_REASON_CONFLICT ||
        ((decoded.state == COMPANION_UART_OWNER_RESULT_ACCEPTED) !=
         (decoded.reason == COMPANION_UART_OWNER_REASON_OK))) {
        return COMPANION_UART_INVALID_TYPE;
    }
    *result = decoded;
    return COMPANION_UART_OK;
}
