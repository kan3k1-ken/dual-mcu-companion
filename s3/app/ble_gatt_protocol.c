#include "ble_gatt_protocol.h"

#include <string.h>

#define COMPANION_S3_BLE_GATT_SERIAL_HALF_RANGE (0x7FFFFFFFUL)

static bool all_zero(const uint8_t *bytes, size_t length) {
    size_t index;

    if (bytes == NULL) {
        return false;
    }
    for (index = 0U; index < length; ++index) {
        if (bytes[index] != 0U) {
            return false;
        }
    }
    return true;
}

static bool any_nonzero(const uint8_t *bytes, size_t length) {
    size_t index;

    if (bytes == NULL) {
        return false;
    }
    for (index = 0U; index < length; ++index) {
        if (bytes[index] != 0U) {
            return true;
        }
    }
    return false;
}

static void wipe(void *buffer, size_t length) {
    volatile uint8_t *bytes = (volatile uint8_t *)buffer;

    if (bytes == NULL) {
        return;
    }
    while (length-- > 0U) {
        *bytes++ = 0U;
    }
}

static void put_u16(uint8_t *wire, uint16_t value) {
    wire[0] = (uint8_t)(value & 0xFFU);
    wire[1] = (uint8_t)((value >> 8U) & 0xFFU);
}

static void put_u32(uint8_t *wire, uint32_t value) {
    wire[0] = (uint8_t)(value & 0xFFU);
    wire[1] = (uint8_t)((value >> 8U) & 0xFFU);
    wire[2] = (uint8_t)((value >> 16U) & 0xFFU);
    wire[3] = (uint8_t)((value >> 24U) & 0xFFU);
}

static uint16_t get_u16(const uint8_t *wire) {
    return (uint16_t)wire[0] | (uint16_t)((uint16_t)wire[1] << 8U);
}

static uint32_t get_u32(const uint8_t *wire) {
    return (uint32_t)wire[0] | ((uint32_t)wire[1] << 8U) | ((uint32_t)wire[2] << 16U) |
           ((uint32_t)wire[3] << 24U);
}

static bool timestamp_is_fresh(uint32_t now_ms, uint32_t timestamp_ms) {
    const uint32_t age = now_ms - timestamp_ms;
    const uint32_t future = timestamp_ms - now_ms;

    if (now_ms == 0U || timestamp_ms == 0U) {
        return false;
    }
    return age <= COMPANION_S3_BLE_GATT_MAX_CLOCK_SKEW_MS ||
           future <= COMPANION_S3_BLE_GATT_MAX_CLOCK_SKEW_MS;
}

static bool serially_newer(uint32_t value, uint32_t previous) {
    const uint32_t distance = value - previous;

    return distance != 0U && distance < COMPANION_S3_BLE_GATT_SERIAL_HALF_RANGE;
}

bool companion_s3_ble_gatt_frame_is_valid(const companion_s3_ble_gatt_frame_t *frame) {
    if (frame == NULL || frame->flags != 0U ||
        frame->operation >= COMPANION_S3_BLE_GATT_OPERATION_COUNT || frame->peer_nonce == 0U ||
        frame->timestamp_ms == 0U || frame->request_id == 0U ||
        frame->payload_length > COMPANION_S3_BLE_GATT_MAX_PAYLOAD_SIZE) {
        return false;
    }
    switch (frame->operation) {
    case COMPANION_S3_BLE_GATT_OPERATION_CAPABILITY_READ:
        return frame->payload_length == 0U &&
               all_zero(frame->pop_tag, COMPANION_S3_BLE_GATT_POP_TAG_SIZE);
    case COMPANION_S3_BLE_GATT_OPERATION_POP_RESPONSE:
        return frame->payload_length == 0U &&
               any_nonzero(frame->pop_tag, COMPANION_S3_BLE_GATT_POP_TAG_SIZE);
    case COMPANION_S3_BLE_GATT_OPERATION_PROVISIONING_WRITE:
        return frame->payload_length != 0U &&
               all_zero(frame->pop_tag, COMPANION_S3_BLE_GATT_POP_TAG_SIZE);
    case COMPANION_S3_BLE_GATT_OPERATION_COUNT:
    default:
        return false;
    }
}

size_t companion_s3_ble_gatt_frame_encode(const companion_s3_ble_gatt_frame_t *frame, uint8_t *wire,
                                          size_t wire_capacity) {
    size_t total_length;

    if (!companion_s3_ble_gatt_frame_is_valid(frame) || wire == NULL) {
        return 0U;
    }
    total_length = COMPANION_S3_BLE_GATT_FRAME_HEADER_SIZE + frame->payload_length;
    if (total_length > wire_capacity || total_length > COMPANION_S3_BLE_GATT_MAX_FRAME_SIZE) {
        return 0U;
    }
    wire[0] = COMPANION_S3_BLE_GATT_PROTOCOL_VERSION;
    wire[1] = (uint8_t)frame->operation;
    put_u16(&wire[2], frame->flags);
    put_u32(&wire[4], frame->peer_nonce);
    put_u32(&wire[8], frame->timestamp_ms);
    put_u32(&wire[12], frame->request_id);
    (void)memcpy(&wire[16], frame->pop_tag, COMPANION_S3_BLE_GATT_POP_TAG_SIZE);
    put_u16(&wire[48], frame->payload_length);
    if (frame->payload_length != 0U) {
        (void)memcpy(&wire[COMPANION_S3_BLE_GATT_FRAME_HEADER_SIZE], frame->payload,
                     frame->payload_length);
    }
    return total_length;
}

bool companion_s3_ble_gatt_frame_decode(const uint8_t *wire, size_t wire_length,
                                        companion_s3_ble_gatt_frame_t *frame) {
    companion_s3_ble_gatt_frame_t candidate;
    size_t expected_length;

    if (wire == NULL || frame == NULL || wire_length < COMPANION_S3_BLE_GATT_FRAME_HEADER_SIZE ||
        wire_length > COMPANION_S3_BLE_GATT_MAX_FRAME_SIZE ||
        wire[0] != COMPANION_S3_BLE_GATT_PROTOCOL_VERSION) {
        return false;
    }
    (void)memset(&candidate, 0, sizeof(candidate));
    candidate.operation = (companion_s3_ble_gatt_operation_t)wire[1];
    candidate.flags = get_u16(&wire[2]);
    candidate.peer_nonce = get_u32(&wire[4]);
    candidate.timestamp_ms = get_u32(&wire[8]);
    candidate.request_id = get_u32(&wire[12]);
    (void)memcpy(candidate.pop_tag, &wire[16], sizeof(candidate.pop_tag));
    candidate.payload_length = get_u16(&wire[48]);
    expected_length = COMPANION_S3_BLE_GATT_FRAME_HEADER_SIZE + candidate.payload_length;
    if (expected_length != wire_length ||
        candidate.payload_length > COMPANION_S3_BLE_GATT_MAX_PAYLOAD_SIZE ||
        (candidate.payload_length != 0U && candidate.payload_length > sizeof(candidate.payload))) {
        wipe(&candidate, sizeof(candidate));
        return false;
    }
    if (candidate.payload_length != 0U) {
        (void)memcpy(candidate.payload, &wire[COMPANION_S3_BLE_GATT_FRAME_HEADER_SIZE],
                     candidate.payload_length);
    }
    if (!companion_s3_ble_gatt_frame_is_valid(&candidate)) {
        wipe(&candidate, sizeof(candidate));
        return false;
    }
    *frame = candidate;
    wipe(&candidate, sizeof(candidate));
    return true;
}

bool companion_s3_ble_gatt_session_init(companion_s3_ble_gatt_session_t *session,
                                        uint32_t challenge_ttl_ms) {
    if (session == NULL || challenge_ttl_ms == 0U) {
        return false;
    }
    (void)memset(session, 0, sizeof(*session));
    session->challenge_ttl_ms = challenge_ttl_ms;
    return true;
}

bool companion_s3_ble_gatt_session_connect(companion_s3_ble_gatt_session_t *session,
                                           uint32_t peer_id, uint32_t now_ms,
                                           companion_s3_ble_gatt_random_fn random,
                                           void *random_context) {
    if (session == NULL || peer_id == 0U || now_ms == 0U || random == NULL) {
        return false;
    }
    companion_s3_ble_gatt_session_disconnect(session);
    if (!random(random_context, session->challenge, sizeof(session->challenge)) ||
        !any_nonzero(session->challenge, sizeof(session->challenge))) {
        wipe(session->challenge, sizeof(session->challenge));
        return false;
    }
    session->peer_id = peer_id;
    session->challenge_nonce = get_u32(session->challenge);
    if (session->challenge_nonce == 0U) {
        session->challenge_nonce = 1U;
    }
    session->challenge_expires_ms = now_ms + session->challenge_ttl_ms;
    session->connected = true;
    session->challenge_valid = true;
    return true;
}

void companion_s3_ble_gatt_session_disconnect(companion_s3_ble_gatt_session_t *session) {
    if (session == NULL) {
        return;
    }
    wipe(session->challenge, sizeof(session->challenge));
    session->peer_id = 0U;
    session->challenge_nonce = 0U;
    session->challenge_expires_ms = 0U;
    session->last_request_nonce = 0U;
    session->connected = false;
    session->challenge_valid = false;
    session->pop_attempted = false;
    session->authenticated = false;
    session->has_last_request = false;
}

bool companion_s3_ble_gatt_session_get_challenge(const companion_s3_ble_gatt_session_t *session,
                                                 uint8_t *challenge, size_t challenge_capacity,
                                                 uint32_t *challenge_nonce) {
    if (session == NULL || challenge == NULL || challenge_nonce == NULL ||
        challenge_capacity < sizeof(session->challenge) || !session->connected ||
        !session->challenge_valid) {
        return false;
    }
    (void)memcpy(challenge, session->challenge, sizeof(session->challenge));
    *challenge_nonce = session->challenge_nonce;
    return true;
}

bool companion_s3_ble_gatt_session_is_authenticated(
    const companion_s3_ble_gatt_session_t *session) {
    return session != NULL && session->connected && session->authenticated;
}

companion_s3_ble_gatt_protocol_reason_t companion_s3_ble_gatt_session_accept_pop(
    companion_s3_ble_gatt_session_t *session, const companion_s3_ble_gatt_frame_t *frame,
    uint32_t now_ms, companion_s3_ble_gatt_verify_pop_fn verify, void *verify_context) {
    uint8_t challenge[COMPANION_S3_BLE_GATT_CHALLENGE_SIZE];
    bool verified;

    if (session == NULL || frame == NULL || verify == NULL) {
        return COMPANION_S3_BLE_GATT_PROTOCOL_INVALID_ARGUMENT;
    }
    if (!session->connected) {
        return COMPANION_S3_BLE_GATT_PROTOCOL_NOT_CONNECTED;
    }
    if (session->pop_attempted || session->authenticated || !session->challenge_valid) {
        return COMPANION_S3_BLE_GATT_PROTOCOL_POP_REJECTED;
    }
    if (frame->operation != COMPANION_S3_BLE_GATT_OPERATION_POP_RESPONSE ||
        !companion_s3_ble_gatt_frame_is_valid(frame) ||
        frame->peer_nonce != session->challenge_nonce) {
        return COMPANION_S3_BLE_GATT_PROTOCOL_POP_REJECTED;
    }
    if (!timestamp_is_fresh(now_ms, frame->timestamp_ms) ||
        (uint32_t)(now_ms - session->challenge_expires_ms) <
            COMPANION_S3_BLE_GATT_SERIAL_HALF_RANGE) {
        return COMPANION_S3_BLE_GATT_PROTOCOL_STALE;
    }
    (void)memcpy(challenge, session->challenge, sizeof(challenge));
    session->pop_attempted = true;
    session->challenge_valid = false;
    verified = verify(verify_context, session->peer_id, challenge, sizeof(challenge),
                      frame->pop_tag, sizeof(frame->pop_tag));
    wipe(challenge, sizeof(challenge));
    if (!verified) {
        session->authenticated = false;
        return COMPANION_S3_BLE_GATT_PROTOCOL_POP_REJECTED;
    }
    session->authenticated = true;
    return COMPANION_S3_BLE_GATT_PROTOCOL_OK;
}

companion_s3_ble_gatt_protocol_reason_t companion_s3_ble_gatt_session_accept_request(
    companion_s3_ble_gatt_session_t *session, const companion_s3_ble_gatt_frame_t *frame,
    uint32_t now_ms, uint8_t *payload, size_t payload_capacity, size_t *payload_length) {
    if (session == NULL || frame == NULL || payload == NULL || payload_length == NULL) {
        return COMPANION_S3_BLE_GATT_PROTOCOL_INVALID_ARGUMENT;
    }
    *payload_length = 0U;
    if (!session->connected || !session->authenticated) {
        return COMPANION_S3_BLE_GATT_PROTOCOL_AUTH_REQUIRED;
    }
    if (!companion_s3_ble_gatt_frame_is_valid(frame) ||
        frame->operation != COMPANION_S3_BLE_GATT_OPERATION_PROVISIONING_WRITE) {
        return COMPANION_S3_BLE_GATT_PROTOCOL_INVALID_FRAME;
    }
    if (!timestamp_is_fresh(now_ms, frame->timestamp_ms)) {
        return COMPANION_S3_BLE_GATT_PROTOCOL_STALE;
    }
    if (session->has_last_request &&
        !serially_newer(frame->peer_nonce, session->last_request_nonce)) {
        return COMPANION_S3_BLE_GATT_PROTOCOL_REPLAY;
    }
    if (frame->payload_length > payload_capacity) {
        return COMPANION_S3_BLE_GATT_PROTOCOL_BOUNDS;
    }
    (void)memcpy(payload, frame->payload, frame->payload_length);
    *payload_length = frame->payload_length;
    session->last_request_nonce = frame->peer_nonce;
    session->has_last_request = true;
    return COMPANION_S3_BLE_GATT_PROTOCOL_OK;
}
