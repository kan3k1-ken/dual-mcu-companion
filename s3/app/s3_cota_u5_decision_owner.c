#include "s3_cota_u5_decision_owner.h"

#include <limits.h>
#include <string.h>

static uint32_t read32(const uint8_t *bytes) {
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8U) | ((uint32_t)bytes[2] << 16U) |
           ((uint32_t)bytes[3] << 24U);
}

static bool nonzero(const uint8_t *bytes, size_t length) {
    uint8_t value = 0U;
    if (bytes == NULL) {
        return false;
    }
    for (size_t index = 0U; index < length; ++index) {
        value |= bytes[index];
    }
    return value != 0U;
}

bool companion_s3_cota_u5_decision_owner_init(companion_s3_cota_u5_decision_owner_t *owner,
                                              companion_s3_cota_session_owner_t *session,
                                              uint32_t timeout_ms) {
    if (owner == NULL || session == NULL || timeout_ms == 0U || timeout_ms > (uint32_t)INT32_MAX) {
        return false;
    }
    memset(owner, 0, sizeof(*owner));
    owner->session_owner = session;
    owner->timeout_ms = timeout_ms;
    owner->initialized = true;
    return true;
}

void companion_s3_cota_u5_decision_owner_invalidate(companion_s3_cota_u5_decision_owner_t *owner) {
    if (owner == NULL) {
        return;
    }
    memset(owner->body, 0, sizeof(owner->body));
    memset(owner->decision_sha256, 0, sizeof(owner->decision_sha256));
    memset(owner->session, 0, sizeof(owner->session));
    owner->transaction = 0U;
    owner->sequence = 0U;
    owner->requested_at_ms = 0U;
    owner->acknowledged_at_ms = 0U;
    owner->pending = false;
    owner->requested = false;
    owner->acknowledged = false;
}

bool companion_s3_cota_u5_decision_owner_start(
    companion_s3_cota_u5_decision_owner_t *owner,
    const uint8_t body[COMPANION_S3_COTA_DECISION_BODY_BYTES],
    const uint8_t decision_sha256[COMPANION_S3_COTA_U5_DECISION_ID_BYTES], uint32_t now_ms) {
    uint8_t session[COMPANION_S3_COTA_SESSION_BYTES];
    if (owner == NULL || !owner->initialized || owner->pending ||
        !companion_s3_cota_decision_body_validate(body) ||
        !nonzero(decision_sha256, COMPANION_S3_COTA_U5_DECISION_ID_BYTES) ||
        companion_s3_cota_session_owner_state(owner->session_owner) !=
            COMPANION_S3_COTA_SESSION_ESTABLISHED ||
        !companion_s3_cota_session_owner_get_session(owner->session_owner, session)) {
        return false;
    }
    if (owner->requested && (memcmp(owner->session, session, sizeof(session)) != 0 ||
                             (uint32_t)(now_ms - owner->requested_at_ms) > (uint32_t)INT32_MAX)) {
        companion_s3_cota_u5_decision_owner_invalidate(owner);
    }
    if (owner->requested &&
        (memcmp(owner->body, body, sizeof(owner->body)) != 0 ||
         memcmp(owner->decision_sha256, decision_sha256, sizeof(owner->decision_sha256)) != 0)) {
        companion_s3_cota_u5_decision_owner_invalidate(owner);
        return false;
    }
    if (owner->acknowledged || (owner->requested && (uint32_t)(now_ms - owner->requested_at_ms) <
                                                        COMPANION_S3_COTA_U5_DECISION_RETRY_MS)) {
        return false;
    }
    const uint32_t sequence = owner->session_owner->next_sequence;
    const uint32_t transaction = read32(body + 4U);
    if (!companion_s3_cota_session_owner_request(
            owner->session_owner, COMPANION_S3_COTA_OP_DECIDE, transaction, body,
            COMPANION_S3_COTA_DECISION_BODY_BYTES, owner->timeout_ms)) {
        companion_s3_cota_u5_decision_owner_invalidate(owner);
        return false;
    }
    memcpy(owner->body, body, sizeof(owner->body));
    memcpy(owner->decision_sha256, decision_sha256, sizeof(owner->decision_sha256));
    memcpy(owner->session, session, sizeof(owner->session));
    owner->transaction = transaction;
    owner->sequence = sequence;
    owner->requested_at_ms = now_ms;
    owner->requested = true;
    owner->pending = true;
    owner->acknowledged = false;
    return true;
}

bool companion_s3_cota_u5_decision_owner_poll(companion_s3_cota_u5_decision_owner_t *owner,
                                              uint32_t now_ms) {
    companion_s3_cota_frame_t frame;
    uint8_t session[COMPANION_S3_COTA_SESSION_BYTES];
    size_t length = 0U;
    if (owner == NULL || !owner->initialized ||
        !companion_s3_cota_session_owner_get_session(owner->session_owner, session) ||
        (owner->requested && memcmp(owner->session, session, sizeof(session)) != 0) ||
        (owner->pending && (uint32_t)(now_ms - owner->requested_at_ms) > (uint32_t)INT32_MAX)) {
        companion_s3_cota_u5_decision_owner_invalidate(owner);
        return false;
    }
    if (!owner->pending) {
        return true;
    }
    if (companion_s3_cota_session_owner_state(owner->session_owner) !=
        COMPANION_S3_COTA_SESSION_RESPONSE_READY) {
        return !companion_s3_cota_session_owner_needs_recovery(owner->session_owner);
    }
    if (!companion_s3_cota_session_owner_take_response(owner->session_owner, owner->response,
                                                       sizeof(owner->response), &length) ||
        !companion_s3_cota_decode(owner->response, length, &frame) ||
        frame.operation != COMPANION_S3_COTA_OP_DECIDE || frame.transaction != owner->transaction ||
        frame.sequence != owner->sequence ||
        memcmp(frame.session, owner->session, sizeof(owner->session)) != 0) {
        companion_s3_cota_session_owner_invalidate(owner->session_owner);
        companion_s3_cota_u5_decision_owner_invalidate(owner);
        return false;
    }
    owner->pending = false;
    owner->acknowledged = false;
    if (frame.flags == 3U && frame.payload_length == 2U && frame.payload[1] == 0U &&
        (frame.payload[0] == 1U || frame.payload[0] == 2U || frame.payload[0] == 4U)) {
        return true;
    }
    if (frame.flags != 1U || frame.payload_length != sizeof(owner->decision_sha256) ||
        memcmp(frame.payload, owner->decision_sha256, sizeof(owner->decision_sha256)) != 0) {
        companion_s3_cota_session_owner_invalidate(owner->session_owner);
        companion_s3_cota_u5_decision_owner_invalidate(owner);
        return false;
    }
    owner->acknowledged_at_ms = now_ms;
    owner->acknowledged = true;
    return true;
}

bool companion_s3_cota_u5_decision_owner_response_verified(
    const companion_s3_cota_u5_decision_owner_t *owner,
    const uint8_t body[COMPANION_S3_COTA_DECISION_BODY_BYTES],
    const uint8_t decision_sha256[COMPANION_S3_COTA_U5_DECISION_ID_BYTES]) {
    uint8_t session[COMPANION_S3_COTA_SESSION_BYTES];
    return owner != NULL && owner->initialized && owner->requested && owner->acknowledged &&
           !owner->pending && body != NULL && decision_sha256 != NULL &&
           companion_s3_cota_session_owner_get_session(owner->session_owner, session) &&
           memcmp(owner->session, session, sizeof(session)) == 0 &&
           memcmp(owner->body, body, sizeof(owner->body)) == 0 &&
           memcmp(owner->decision_sha256, decision_sha256, sizeof(owner->decision_sha256)) == 0;
}

bool companion_s3_cota_u5_decision_owner_peer_proven(
    const companion_s3_cota_u5_decision_owner_t *owner,
    const uint8_t body[COMPANION_S3_COTA_DECISION_BODY_BYTES],
    const uint8_t decision_sha256[COMPANION_S3_COTA_U5_DECISION_ID_BYTES],
    const companion_s3_cota_u5_snapshot_owner_t *snapshot_owner,
    const companion_s3_cota_u5_snapshot_expected_t *expected, uint32_t now_ms) {
    companion_s3_cota_snapshot_t snapshot;
    uint32_t received_at_ms;
    if (!companion_s3_cota_u5_decision_owner_response_verified(owner, body, decision_sha256) ||
        snapshot_owner == NULL || expected == NULL ||
        expected->phase != COMPANION_S3_COTA_U5_EXPECT_CANDIDATE || !expected->require_decision ||
        expected->transaction != read32(body + 4U) || expected->trust_epoch != read32(body + 76U) ||
        expected->source_counter != read32(body + 240U) ||
        expected->rollback_floor != read32(body + 248U) ||
        expected->candidate_counter != read32(body + 256U) ||
        memcmp(expected->package_sha256, body + 12U, 32U) != 0 ||
        memcmp(expected->trust_sha256, body + 80U, 32U) != 0 ||
        memcmp(expected->source_sha256, body + 112U, 32U) != 0 ||
        memcmp(expected->candidate_sha256, body + 176U, 32U) != 0 ||
        memcmp(expected->decision_sha256, decision_sha256, 32U) != 0 ||
        snapshot_owner->sequence <= owner->sequence ||
        !companion_s3_cota_u5_snapshot_owner_fresh(snapshot_owner, expected, now_ms, &snapshot,
                                                   &received_at_ms) ||
        (snapshot.flags & COMPANION_S3_COTA_SNAPSHOT_FLAG_DECISION_PRESENT) == 0U ||
        (int32_t)(received_at_ms - owner->acknowledged_at_ms) < 0 ||
        memcmp(snapshot.durable_decision_sha256, decision_sha256, 32U) != 0) {
        return false;
    }
    return true;
}
