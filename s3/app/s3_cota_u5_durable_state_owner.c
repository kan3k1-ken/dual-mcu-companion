#include "s3_cota_u5_durable_state_owner.h"

#include <limits.h>
#include <string.h>

static uint32_t read_le32(const uint8_t *bytes) {
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8U) | ((uint32_t)bytes[2] << 16U) |
           ((uint32_t)bytes[3] << 24U);
}

static bool reserved_zero(const uint8_t *payload) {
    return payload[6] == 0U && payload[7] == 0U && payload[15] == 0U && payload[26] == 0U &&
           payload[27] == 0U;
}

static bool decode_state(const uint8_t *payload, size_t length,
                         companion_s3_cota_u5_durable_state_t *state) {
    companion_s3_cota_u5_durable_state_t candidate;
    if (payload == NULL || state == NULL || length != COMPANION_S3_COTA_U5_DURABLE_STATE_BYTES ||
        memcmp(payload, "U5DS", 4U) != 0 ||
        payload[4] != COMPANION_S3_COTA_U5_DURABLE_STATE_VERSION || payload[5] > 19U ||
        !reserved_zero(payload) || payload[12] > 3U || payload[13] > 3U || payload[14] > 1U ||
        (payload[20] > 5U && payload[20] != UINT8_MAX) || payload[21] > 1U) {
        return false;
    }
    candidate.diagnostic = payload[5];
    candidate.swap_type = read_le32(payload + 8U);
    candidate.image_state = payload[12];
    candidate.admission_result = payload[13];
    candidate.admission_valid = payload[14];
    candidate.admission_transaction = read_le32(payload + 16U);
    candidate.install_result = payload[20];
    candidate.install_valid = payload[21];
    candidate.install_transaction = read_le32(payload + 22U);
    if ((candidate.admission_valid != 0U && candidate.admission_result != 1U) ||
        (candidate.admission_valid == 0U && candidate.admission_transaction != 0U) ||
        (candidate.install_valid != 0U &&
         (candidate.install_result != 1U || candidate.install_transaction == 0U)) ||
        (candidate.install_valid == 0U && candidate.install_transaction != 0U) ||
        (candidate.install_result == UINT8_MAX && candidate.install_valid != 0U)) {
        return false;
    }
    *state = candidate;
    return true;
}

bool companion_s3_cota_u5_durable_state_owner_init(
    companion_s3_cota_u5_durable_state_owner_t *owner,
    companion_s3_cota_session_owner_t *session_owner) {
    if (owner == NULL || session_owner == NULL || !session_owner->initialized) {
        return false;
    }
    memset(owner, 0, sizeof(*owner));
    owner->session_owner = session_owner;
    owner->initialized = true;
    return true;
}

void companion_s3_cota_u5_durable_state_owner_invalidate(
    companion_s3_cota_u5_durable_state_owner_t *owner) {
    if (owner == NULL) {
        return;
    }
    owner->pending = false;
    owner->valid = false;
    owner->peer_error = 0U;
    owner->sequence = 0U;
    owner->diagnostic = COMPANION_S3_COTA_U5_DURABLE_STATE_DIAGNOSTIC_NONE;
    memset(owner->session, 0, sizeof(owner->session));
    memset(owner->response, 0, sizeof(owner->response));
    memset(&owner->state, 0, sizeof(owner->state));
}

bool companion_s3_cota_u5_durable_state_owner_start(
    companion_s3_cota_u5_durable_state_owner_t *owner, uint32_t timeout_ms) {
    uint8_t session[COMPANION_S3_COTA_SESSION_BYTES];
    if (owner == NULL || !owner->initialized || owner->pending || owner->valid ||
        timeout_ms == 0U || timeout_ms > (uint32_t)INT32_MAX ||
        companion_s3_cota_session_owner_state(owner->session_owner) !=
            COMPANION_S3_COTA_SESSION_ESTABLISHED ||
        !owner->session_owner->authenticated ||
        !companion_s3_cota_session_owner_get_session(owner->session_owner, session)) {
        return false;
    }
    owner->sequence = owner->session_owner->next_sequence;
    if (!companion_s3_cota_session_owner_request(owner->session_owner,
                                                 COMPANION_S3_COTA_OP_U5_DURABLE_STATE, 0U, NULL,
                                                 0U, timeout_ms)) {
        return false;
    }
    memcpy(owner->session, session, sizeof(owner->session));
    owner->peer_error = 0U;
    owner->diagnostic = COMPANION_S3_COTA_U5_DURABLE_STATE_DIAGNOSTIC_NONE;
    owner->pending = true;
    return true;
}

bool companion_s3_cota_u5_durable_state_owner_poll(
    companion_s3_cota_u5_durable_state_owner_t *owner) {
    companion_s3_cota_frame_t frame;
    companion_s3_cota_u5_durable_state_t state;
    uint8_t session[COMPANION_S3_COTA_SESSION_BYTES];
    size_t length = 0U;
    if (owner == NULL || !owner->initialized || !owner->pending ||
        companion_s3_cota_session_owner_state(owner->session_owner) !=
            COMPANION_S3_COTA_SESSION_RESPONSE_READY ||
        !companion_s3_cota_session_owner_get_session(owner->session_owner, session) ||
        memcmp(owner->session, session, sizeof(owner->session)) != 0) {
        return false;
    }
    if (!companion_s3_cota_session_owner_take_response(owner->session_owner, owner->response,
                                                       sizeof(owner->response), &length) ||
        !companion_s3_cota_decode(owner->response, length, &frame) ||
        frame.operation != COMPANION_S3_COTA_OP_U5_DURABLE_STATE || frame.transaction != 0U ||
        frame.sequence != owner->sequence ||
        memcmp(frame.session, owner->session, sizeof(owner->session)) != 0) {
        companion_s3_cota_session_owner_invalidate(owner->session_owner);
        companion_s3_cota_u5_durable_state_owner_invalidate(owner);
        owner->diagnostic = COMPANION_S3_COTA_U5_DURABLE_STATE_DIAGNOSTIC_RESPONSE_INVALID;
        return false;
    }
    owner->pending = false;
    if (frame.flags == 3U && frame.payload_length == 2U && frame.payload[1] == 0U &&
        (frame.payload[0] == 1U || frame.payload[0] == 2U || frame.payload[0] == 4U)) {
        owner->diagnostic = COMPANION_S3_COTA_U5_DURABLE_STATE_DIAGNOSTIC_PEER_ERROR;
        owner->peer_error = frame.payload[0];
        return true;
    }
    if (frame.flags != 1U || !decode_state(frame.payload, frame.payload_length, &state)) {
        companion_s3_cota_session_owner_invalidate(owner->session_owner);
        companion_s3_cota_u5_durable_state_owner_invalidate(owner);
        owner->diagnostic = COMPANION_S3_COTA_U5_DURABLE_STATE_DIAGNOSTIC_RESPONSE_INVALID;
        return false;
    }
    owner->state = state;
    owner->valid = true;
    return true;
}

bool companion_s3_cota_u5_durable_state_owner_take(
    companion_s3_cota_u5_durable_state_owner_t *owner,
    companion_s3_cota_u5_durable_state_t *state) {
    if (owner == NULL || state == NULL || !owner->initialized || !owner->valid) {
        return false;
    }
    *state = owner->state;
    owner->valid = false;
    memset(&owner->state, 0, sizeof(owner->state));
    return true;
}

bool companion_s3_cota_u5_durable_state_owner_take_diagnostic(
    companion_s3_cota_u5_durable_state_owner_t *owner,
    companion_s3_cota_u5_durable_state_diagnostic_t *diagnostic, uint8_t *peer_error) {
    if (owner == NULL || diagnostic == NULL || peer_error == NULL || !owner->initialized ||
        owner->diagnostic == COMPANION_S3_COTA_U5_DURABLE_STATE_DIAGNOSTIC_NONE) {
        return false;
    }
    *diagnostic = owner->diagnostic;
    *peer_error = owner->peer_error;
    owner->diagnostic = COMPANION_S3_COTA_U5_DURABLE_STATE_DIAGNOSTIC_NONE;
    owner->peer_error = 0U;
    return true;
}
