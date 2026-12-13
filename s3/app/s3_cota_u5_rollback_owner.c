#include "s3_cota_u5_rollback_owner.h"

#include <limits.h>
#include <string.h>

static uint32_t read32(const uint8_t *bytes) {
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8U) | ((uint32_t)bytes[2] << 16U) |
           ((uint32_t)bytes[3] << 24U);
}

static void write32(uint8_t *bytes, uint32_t value) {
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8U);
    bytes[2] = (uint8_t)(value >> 16U);
    bytes[3] = (uint8_t)(value >> 24U);
}

static bool nonzero(const uint8_t *bytes, size_t length) {
    uint8_t value = 0U;
    for (size_t index = 0U; index < length; ++index) {
        value |= bytes[index];
    }
    return value != 0U;
}

static bool identity_valid(const companion_s3_cota_u5_trial_identity_t *identity) {
    return identity != NULL && identity->image_bytes != 0U &&
           identity->image_bytes <= COMPANION_S3_COTA_U5_TRIAL_MAX_IMAGE_BYTES &&
           identity->security_counter != 0U && nonzero(identity->manifest_sha256, 32U) &&
           nonzero(identity->admission_sha256, 32U) && nonzero(identity->image_sha256, 32U);
}

static bool identity_equal(const companion_s3_cota_u5_trial_identity_t *left,
                           const companion_s3_cota_u5_trial_identity_t *right) {
    return left->image_bytes == right->image_bytes &&
           left->security_counter == right->security_counter &&
           memcmp(left->manifest_sha256, right->manifest_sha256, 32U) == 0 &&
           memcmp(left->admission_sha256, right->admission_sha256, 32U) == 0 &&
           memcmp(left->image_sha256, right->image_sha256, 32U) == 0;
}

bool companion_s3_cota_u5_rollback_owner_init(companion_s3_cota_u5_rollback_owner_t *owner,
                                              companion_s3_cota_session_owner_t *session,
                                              uint32_t timeout_ms) {
    if (owner == NULL || session == NULL || timeout_ms == 0U ||
        timeout_ms > (uint32_t)INT32_MAX / 4U) {
        return false;
    }
    memset(owner, 0, sizeof(*owner));
    owner->session_owner = session;
    owner->timeout_ms = timeout_ms;
    owner->initialized = true;
    return true;
}

void companion_s3_cota_u5_rollback_owner_invalidate(companion_s3_cota_u5_rollback_owner_t *owner) {
    if (owner != NULL && owner->initialized) {
        owner->pending = false;
        owner->requested = false;
        owner->response_state = 0U;
    }
}

bool companion_s3_cota_u5_rollback_owner_start(
    companion_s3_cota_u5_rollback_owner_t *owner, uint32_t transaction,
    const companion_s3_cota_u5_trial_identity_t *identity, uint32_t now_ms) {
    uint8_t session[COMPANION_S3_COTA_SESSION_BYTES];
    uint8_t payload[COMPANION_S3_COTA_U5_TRIAL_IDENTITY_BYTES] = {'C', 'I', 'R', '1', 1U, 1U};
    if (owner == NULL || !owner->initialized || owner->pending || owner->faulted ||
        transaction == 0U || !identity_valid(identity) ||
        companion_s3_cota_session_owner_state(owner->session_owner) !=
            COMPANION_S3_COTA_SESSION_ESTABLISHED ||
        !companion_s3_cota_session_owner_get_session(owner->session_owner, session)) {
        return false;
    }
    if (owner->bound &&
        (owner->transaction != transaction || !identity_equal(&owner->identity, identity))) {
        owner->faulted = true;
        return false;
    }
    if (owner->requested && memcmp(owner->session, session, sizeof(session)) == 0 &&
        (owner->response_state != 0U ||
         (uint32_t)(now_ms - owner->requested_at_ms) < COMPANION_S3_COTA_U5_ROLLBACK_RETRY_MS)) {
        return false;
    }
    write32(payload + 8U, identity->image_bytes);
    write32(payload + 12U, identity->security_counter);
    memcpy(payload + 16U, identity->manifest_sha256, 32U);
    memcpy(payload + 48U, identity->admission_sha256, 32U);
    memcpy(payload + 80U, identity->image_sha256, 32U);
    const uint32_t sequence = owner->session_owner->next_sequence;
    if (!companion_s3_cota_session_owner_request(owner->session_owner,
                                                 COMPANION_S3_COTA_OP_ROLLBACK, transaction,
                                                 payload, sizeof(payload), owner->timeout_ms)) {
        return false;
    }
    owner->identity = *identity;
    owner->transaction = transaction;
    memcpy(owner->session, session, sizeof(session));
    owner->sequence = sequence;
    owner->requested_at_ms = now_ms;
    owner->response_state = 0U;
    owner->error = 0U;
    owner->bound = true;
    owner->pending = true;
    owner->requested = true;
    return true;
}

bool companion_s3_cota_u5_rollback_owner_poll(companion_s3_cota_u5_rollback_owner_t *owner,
                                              uint32_t now_ms) {
    uint8_t session[COMPANION_S3_COTA_SESSION_BYTES];
    companion_s3_cota_frame_t frame;
    size_t length = 0U;
    if (owner == NULL || !owner->initialized) {
        return false;
    }
    if (!companion_s3_cota_session_owner_get_session(owner->session_owner, session) ||
        (owner->requested && memcmp(owner->session, session, sizeof(session)) != 0)) {
        companion_s3_cota_u5_rollback_owner_invalidate(owner);
        return false;
    }
    if (!owner->pending) {
        return !owner->faulted;
    }
    if (companion_s3_cota_session_owner_state(owner->session_owner) !=
        COMPANION_S3_COTA_SESSION_RESPONSE_READY) {
        return !companion_s3_cota_session_owner_needs_recovery(owner->session_owner);
    }
    const bool envelope =
        companion_s3_cota_session_owner_take_response(owner->session_owner, owner->response,
                                                      sizeof(owner->response), &length) &&
        companion_s3_cota_decode(owner->response, length, &frame) &&
        frame.operation == COMPANION_S3_COTA_OP_ROLLBACK &&
        frame.transaction == owner->transaction && frame.sequence == owner->sequence &&
        memcmp(frame.session, owner->session, sizeof(owner->session)) == 0;
    owner->faulted = true;
    if (envelope && frame.flags == 3U && frame.payload_length == 2U && frame.payload[1] == 0U &&
        frame.payload[0] >= 1U && frame.payload[0] <= 12U) {
        owner->error = frame.payload[0];
        owner->faulted =
            owner->error != 3U && owner->error != 4U && owner->error != 5U && owner->error != 6U;
    } else if (envelope && frame.flags == 1U &&
               frame.payload_length == COMPANION_S3_COTA_U5_TRIAL_RESPONSE_BYTES &&
               memcmp(frame.payload, "CRR1", 4U) == 0 &&
               (frame.payload[4] == 1U || frame.payload[4] == 2U) &&
               frame.payload[5] == (frame.payload[4] == 1U ? 1U : 0U) && frame.payload[6] == 3U &&
               frame.payload[7] == 0U &&
               read32(frame.payload + 8U) == owner->identity.image_bytes &&
               read32(frame.payload + 12U) == owner->identity.image_bytes &&
               memcmp(frame.payload + 16U, owner->identity.image_sha256, 32U) == 0) {
        owner->faulted = false;
        owner->response_state = frame.payload[4];
        owner->acknowledged_at_ms = now_ms;
        if (owner->response_state == 1U) {
            memcpy(owner->reset_session, owner->session, sizeof(owner->reset_session));
        }
    }
    owner->pending = false;
    if (owner->faulted) {
        companion_s3_cota_session_owner_invalidate(owner->session_owner);
    }
    return !owner->faulted;
}

bool companion_s3_cota_u5_rollback_owner_reconnect_due(
    const companion_s3_cota_u5_rollback_owner_t *owner, uint32_t now_ms) {
    uint8_t session[COMPANION_S3_COTA_SESSION_BYTES];
    return owner != NULL && owner->initialized && !owner->faulted && !owner->pending &&
           owner->response_state == 1U &&
           companion_s3_cota_session_owner_state(owner->session_owner) ==
               COMPANION_S3_COTA_SESSION_ESTABLISHED &&
           companion_s3_cota_session_owner_get_session(owner->session_owner, session) &&
           memcmp(session, owner->reset_session, sizeof(session)) == 0 &&
           (uint32_t)(now_ms - owner->acknowledged_at_ms) >= owner->timeout_ms * 4U;
}

bool companion_s3_cota_u5_rollback_owner_source_allowed(
    const companion_s3_cota_u5_rollback_owner_t *owner, uint32_t snapshot_sequence,
    uint32_t health_sequence) {
    uint8_t session[COMPANION_S3_COTA_SESSION_BYTES];
    if (owner == NULL || !owner->initialized || owner->pending || owner->faulted ||
        snapshot_sequence == 0U || health_sequence == 0U ||
        !companion_s3_cota_session_owner_get_session(owner->session_owner, session) ||
        (nonzero(owner->reset_session, sizeof(owner->reset_session)) &&
         memcmp(session, owner->reset_session, sizeof(session)) == 0)) {
        return false;
    }
    return !owner->requested || memcmp(session, owner->session, sizeof(session)) != 0 ||
           (snapshot_sequence > owner->sequence && health_sequence > owner->sequence);
}
