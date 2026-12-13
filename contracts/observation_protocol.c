#include "observation_protocol.h"

enum {
    VERSION_OFFSET = 2U,
    TYPE_OFFSET = 3U,
    SEQUENCE_OFFSET = 4U,
    LENGTH_OFFSET = 8U,
    EVENT_ID_OFFSET = 10U,
    OBSERVED_AT_OFFSET = 14U,
    TTL_OFFSET = 18U,
    CONFIDENCE_OFFSET = 22U,
    SOURCE_OFFSET = 24U,
    KIND_OFFSET = 25U,
    PRIVACY_OFFSET = 26U,
    FLAGS_OFFSET = 27U,
    VALENCE_OFFSET = 28U,
    AROUSAL_OFFSET = 30U,
    PROFILE_OFFSET = 32U,
    CRC_OFFSET = 64U,
    PAYLOAD_SIZE = 54U,
    FLAG_IDENTITY_AUTHORITY = 0x01U,
    FLAG_PHYSICAL_INTENT = 0x02U,
    KNOWN_FLAGS = FLAG_IDENTITY_AUTHORITY | FLAG_PHYSICAL_INTENT
};

static uint32_t crc_update(uint32_t crc, uint8_t byte) {
    for (uint32_t bit = 0U, value = crc ^ (uint32_t)byte; bit < 8U; ++bit) {
        value = (value & 1U) != 0U ? (value >> 1U) ^ 0xEDB88320U : value >> 1U;
        crc = value;
    }
    return crc;
}

static uint32_t crc_bytes(const uint8_t *bytes, size_t length) {
    uint32_t crc = UINT32_MAX;
    for (size_t index = 0U; index < length; ++index) {
        crc = crc_update(crc, bytes[index]);
    }
    return crc ^ UINT32_MAX;
}

static void write_u16(uint8_t *bytes, uint16_t value) {
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8U);
}

static void write_u32(uint8_t *bytes, uint32_t value) {
    for (uint32_t index = 0U; index < 4U; ++index) {
        bytes[index] = (uint8_t)(value >> (index * 8U));
    }
}

static uint16_t read_u16(const uint8_t *bytes) {
    return (uint16_t)bytes[0] | ((uint16_t)bytes[1] << 8U);
}

static uint32_t read_u32(const uint8_t *bytes) {
    uint32_t value = 0U;
    for (uint32_t index = 0U; index < 4U; ++index) {
        value |= (uint32_t)bytes[index] << (index * 8U);
    }
    return value;
}

static bool valid_frame(const companion_observation_frame_t *frame) {
    return frame != NULL && frame->event_id != 0U && frame->ttl_ms != 0U &&
           frame->ttl_ms <= COMPANION_OBSERVATION_MAX_TTL_MS && frame->confidence <= 1000U &&
           frame->source >= COMPANION_OBSERVATION_SOURCE_CAMERA &&
           frame->source < COMPANION_OBSERVATION_SOURCE_COUNT &&
           frame->kind >= COMPANION_OBSERVATION_KIND_VOICE_AFFECT &&
           frame->kind < COMPANION_OBSERVATION_KIND_COUNT &&
           (frame->privacy == COMPANION_OBSERVATION_PRIVACY_AUTHORIZED ||
            frame->privacy == COMPANION_OBSERVATION_PRIVACY_REVOKED) &&
           frame->valence >= -1000 && frame->valence <= 1000 && frame->arousal <= 1000U &&
           !frame->identity_authority_claimed && !frame->physical_intent_claimed;
}

size_t companion_observation_encode(const companion_observation_frame_t *frame, uint8_t *bytes,
                                    size_t bytes_capacity) {
    if (!valid_frame(frame) || bytes == NULL || bytes_capacity < COMPANION_OBSERVATION_FRAME_SIZE) {
        return 0U;
    }
    bytes[0] = COMPANION_OBSERVATION_SYNC_0;
    bytes[1] = COMPANION_OBSERVATION_SYNC_1;
    bytes[VERSION_OFFSET] = COMPANION_OBSERVATION_PROTOCOL_VERSION;
    bytes[TYPE_OFFSET] = COMPANION_OBSERVATION_FRAME_TYPE;
    write_u32(&bytes[SEQUENCE_OFFSET], frame->sequence);
    write_u16(&bytes[LENGTH_OFFSET], PAYLOAD_SIZE);
    write_u32(&bytes[EVENT_ID_OFFSET], frame->event_id);
    write_u32(&bytes[OBSERVED_AT_OFFSET], frame->observed_at_ms);
    write_u32(&bytes[TTL_OFFSET], frame->ttl_ms);
    write_u16(&bytes[CONFIDENCE_OFFSET], frame->confidence);
    bytes[SOURCE_OFFSET] = (uint8_t)frame->source;
    bytes[KIND_OFFSET] = (uint8_t)frame->kind;
    bytes[PRIVACY_OFFSET] = (uint8_t)frame->privacy;
    bytes[FLAGS_OFFSET] = 0U;
    write_u16(&bytes[VALENCE_OFFSET], (uint16_t)frame->valence);
    write_u16(&bytes[AROUSAL_OFFSET], frame->arousal);
    for (size_t index = 0U; index < COMPANION_OBSERVATION_PROFILE_SIZE; ++index) {
        bytes[PROFILE_OFFSET + index] = frame->candidate_profile[index];
    }
    write_u32(&bytes[CRC_OFFSET], crc_bytes(&bytes[VERSION_OFFSET], CRC_OFFSET - VERSION_OFFSET));
    return COMPANION_OBSERVATION_FRAME_SIZE;
}

companion_observation_status_t companion_observation_decode(const uint8_t *bytes,
                                                            size_t bytes_length,
                                                            companion_observation_frame_t *frame) {
    companion_observation_frame_t decoded;
    uint8_t flags;

    if (bytes == NULL || frame == NULL) {
        return COMPANION_OBSERVATION_INVALID_ARGUMENT;
    }
    if (bytes_length != COMPANION_OBSERVATION_FRAME_SIZE) {
        return COMPANION_OBSERVATION_INVALID_LENGTH;
    }
    if (bytes[0] != COMPANION_OBSERVATION_SYNC_0 || bytes[1] != COMPANION_OBSERVATION_SYNC_1) {
        return COMPANION_OBSERVATION_INVALID_SYNC;
    }
    if (bytes[VERSION_OFFSET] != COMPANION_OBSERVATION_PROTOCOL_VERSION) {
        return COMPANION_OBSERVATION_INVALID_VERSION;
    }
    if (bytes[TYPE_OFFSET] != COMPANION_OBSERVATION_FRAME_TYPE) {
        return COMPANION_OBSERVATION_INVALID_TYPE;
    }
    if (read_u16(&bytes[LENGTH_OFFSET]) != PAYLOAD_SIZE) {
        return COMPANION_OBSERVATION_INVALID_LENGTH;
    }
    if (read_u32(&bytes[CRC_OFFSET]) !=
        crc_bytes(&bytes[VERSION_OFFSET], CRC_OFFSET - VERSION_OFFSET)) {
        return COMPANION_OBSERVATION_INVALID_CRC;
    }
    flags = bytes[FLAGS_OFFSET];
    if ((flags & ~KNOWN_FLAGS) != 0U) {
        return COMPANION_OBSERVATION_INVALID_VALUE;
    }
    decoded = (companion_observation_frame_t){
        .sequence = read_u32(&bytes[SEQUENCE_OFFSET]),
        .event_id = read_u32(&bytes[EVENT_ID_OFFSET]),
        .observed_at_ms = read_u32(&bytes[OBSERVED_AT_OFFSET]),
        .ttl_ms = read_u32(&bytes[TTL_OFFSET]),
        .confidence = read_u16(&bytes[CONFIDENCE_OFFSET]),
        .source = (companion_observation_source_t)bytes[SOURCE_OFFSET],
        .kind = (companion_observation_kind_t)bytes[KIND_OFFSET],
        .privacy = (companion_observation_privacy_t)bytes[PRIVACY_OFFSET],
        .valence = (int16_t)read_u16(&bytes[VALENCE_OFFSET]),
        .arousal = read_u16(&bytes[AROUSAL_OFFSET]),
        .identity_authority_claimed = (flags & FLAG_IDENTITY_AUTHORITY) != 0U,
        .physical_intent_claimed = (flags & FLAG_PHYSICAL_INTENT) != 0U,
    };
    for (size_t index = 0U; index < COMPANION_OBSERVATION_PROFILE_SIZE; ++index) {
        decoded.candidate_profile[index] = bytes[PROFILE_OFFSET + index];
    }
    if (!valid_frame(&decoded)) {
        return COMPANION_OBSERVATION_INVALID_VALUE;
    }
    *frame = decoded;
    return COMPANION_OBSERVATION_OK;
}
