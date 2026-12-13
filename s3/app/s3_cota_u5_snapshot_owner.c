#include "s3_cota_u5_snapshot_owner.h"
#include "cota_successor_binding.h"

#include <limits.h>
#include <string.h>

static bool nonzero(const uint8_t *bytes, size_t length) {
    uint8_t value = 0U;
    for (size_t index = 0U; index < length; ++index) {
        value |= bytes[index];
    }
    return value != 0U;
}

static bool bounded(const char *value) {
    return value != NULL && value[0] != '\0' &&
           memchr(value, '\0', COMPANION_S3_COTA_SNAPSHOT_STRING_BYTES) != NULL;
}

static bool confirmed_phase(companion_s3_cota_u5_snapshot_phase_t phase) {
    return phase == COMPANION_S3_COTA_U5_EXPECT_CONFIRMED ||
           phase == COMPANION_S3_COTA_U5_EXPECT_TERMINAL_CONFIRMED ||
           phase == COMPANION_S3_COTA_U5_EXPECT_TRIAL_PREDECESSOR;
}

static bool terminal_read_only(companion_s3_cota_u5_snapshot_phase_t phase) {
    return phase == COMPANION_S3_COTA_U5_EXPECT_TERMINAL_CONFIRMED ||
           phase == COMPANION_S3_COTA_U5_EXPECT_TRIAL_PREDECESSOR;
}

static bool session_allowed(const companion_s3_cota_u5_snapshot_owner_t *owner,
                            const companion_s3_cota_u5_snapshot_expected_t *expected) {
    return !terminal_read_only(expected->phase) ||
           (owner->session_owner->authenticated && !owner->session_owner->legacy_session);
}

static bool expected_valid(const companion_s3_cota_u5_snapshot_expected_t *expected) {
    if (expected == NULL || !nonzero(expected->trust_sha256, 32U) || !bounded(expected->hardware)) {
        return false;
    }
    if (expected->phase == COMPANION_S3_COTA_U5_EXPECT_PREFLIGHT_SOURCE) {
        return expected->transaction == 0U && expected->rollback_floor == 0U &&
               expected->source_counter == 0U && expected->candidate_counter == 0U &&
               !expected->require_decision && !nonzero(expected->package_sha256, 32U) &&
               !nonzero(expected->source_sha256, 32U) &&
               !nonzero(expected->candidate_sha256, 32U) &&
               !nonzero(expected->decision_sha256, 32U) && expected->source_version[0] == '\0' &&
               expected->candidate_version[0] == '\0';
    }
    if (confirmed_phase(expected->phase)) {
        return expected->transaction != 0U && expected->candidate_counter != 0U &&
               expected->candidate_counter == expected->rollback_floor &&
               expected->source_counter <= expected->candidate_counter &&
               expected->require_decision && nonzero(expected->package_sha256, 32U) &&
               nonzero(expected->trust_sha256, 32U) && nonzero(expected->source_sha256, 32U) &&
               nonzero(expected->candidate_sha256, 32U) &&
               nonzero(expected->decision_sha256, 32U) && bounded(expected->hardware) &&
               bounded(expected->source_version) && bounded(expected->candidate_version);
    }
    return expected->transaction != 0U && expected->source_counter >= expected->rollback_floor &&
           expected->candidate_counter > expected->rollback_floor &&
           (expected->phase == COMPANION_S3_COTA_U5_EXPECT_SOURCE ||
            expected->phase == COMPANION_S3_COTA_U5_EXPECT_CANDIDATE) &&
           nonzero(expected->package_sha256, 32U) && nonzero(expected->source_sha256, 32U) &&
           nonzero(expected->candidate_sha256, 32U) &&
           (!expected->require_decision || nonzero(expected->decision_sha256, 32U)) &&
           bounded(expected->source_version) && bounded(expected->candidate_version);
}

static bool expected_equal(const companion_s3_cota_u5_snapshot_expected_t *left,
                           const companion_s3_cota_u5_snapshot_expected_t *right) {
    return left != NULL && right != NULL && left->transaction == right->transaction &&
           left->trust_epoch == right->trust_epoch &&
           left->rollback_floor == right->rollback_floor &&
           left->source_counter == right->source_counter &&
           left->candidate_counter == right->candidate_counter && left->phase == right->phase &&
           left->require_decision == right->require_decision &&
           memcmp(left->package_sha256, right->package_sha256, 32U) == 0 &&
           memcmp(left->trust_sha256, right->trust_sha256, 32U) == 0 &&
           memcmp(left->source_sha256, right->source_sha256, 32U) == 0 &&
           memcmp(left->candidate_sha256, right->candidate_sha256, 32U) == 0 &&
           memcmp(left->decision_sha256, right->decision_sha256, 32U) == 0 &&
           strcmp(left->hardware, right->hardware) == 0 &&
           strcmp(left->source_version, right->source_version) == 0 &&
           strcmp(left->candidate_version, right->candidate_version) == 0;
}

static bool snapshot_matches(const companion_s3_cota_u5_snapshot_expected_t *expected,
                             const companion_s3_cota_snapshot_t *snapshot, uint16_t version) {
    if (expected->phase == COMPANION_S3_COTA_U5_EXPECT_PREFLIGHT_SOURCE) {
        const uint16_t source_flags = COMPANION_S3_COTA_SNAPSHOT_FLAG_VALID |
                                      COMPANION_S3_COTA_SNAPSHOT_FLAG_CONFIRMED |
                                      COMPANION_S3_COTA_SNAPSHOT_FLAG_TRUST_PRESENT;
        return version == COMPANION_S3_COTA_SNAPSHOT_VERSION && snapshot->flags == source_flags &&
               snapshot->active_transaction == 0U && snapshot->trial_attempts == 0U &&
               !snapshot->candidate_running && snapshot->trust_epoch == expected->trust_epoch &&
               memcmp(snapshot->trust_sha256, expected->trust_sha256, 32U) == 0 &&
               !nonzero(snapshot->active_package_sha256, 32U) &&
               !nonzero(snapshot->durable_decision_sha256, 32U) &&
               strcmp(snapshot->hardware, expected->hardware) == 0;
    }
    const bool candidate = expected->phase == COMPANION_S3_COTA_U5_EXPECT_CANDIDATE;
    const bool confirmed = confirmed_phase(expected->phase);
    const bool decision =
        (snapshot->flags & COMPANION_S3_COTA_SNAPSHOT_FLAG_DECISION_PRESENT) != 0U;
    if ((expected->phase == COMPANION_S3_COTA_U5_EXPECT_TRIAL_PREDECESSOR &&
         snapshot->active_transaction != expected->transaction) ||
        (!confirmed && snapshot->active_transaction != expected->transaction) ||
        (confirmed && snapshot->active_transaction != 0U &&
         snapshot->active_transaction != expected->transaction) ||
        snapshot->trust_epoch != expected->trust_epoch ||
        snapshot->rollback_floor != expected->rollback_floor ||
        (!confirmed &&
         memcmp(snapshot->active_package_sha256, expected->package_sha256, 32U) != 0) ||
        memcmp(snapshot->trust_sha256, expected->trust_sha256, 32U) != 0 ||
        strcmp(snapshot->hardware, expected->hardware) != 0 ||
        (expected->require_decision && !decision) ||
        (decision &&
         memcmp(snapshot->durable_decision_sha256, expected->decision_sha256, 32U) != 0) ||
        (confirmed &&
         (snapshot->active_transaction == 0U
              ? nonzero(snapshot->active_package_sha256, 32U)
              : memcmp(snapshot->active_package_sha256, expected->package_sha256, 32U) != 0))) {
        return false;
    }
    if (candidate) {
        return version == COMPANION_S3_COTA_SNAPSHOT_VERSION && snapshot->candidate_running &&
               (snapshot->flags & COMPANION_S3_COTA_SNAPSHOT_FLAG_CONFIRMED) == 0U &&
               snapshot->trial_attempts >= 1U && snapshot->trial_attempts <= 3U &&
               snapshot->security_counter == expected->candidate_counter &&
               memcmp(snapshot->image_sha256, expected->candidate_sha256, 32U) == 0 &&
               strcmp(snapshot->version, expected->candidate_version) == 0;
    }
    if (confirmed) {
        return (!terminal_read_only(expected->phase) ||
                version == COMPANION_S3_COTA_SNAPSHOT_VERSION) &&
               !snapshot->candidate_running && snapshot->trial_attempts == 0U &&
               (snapshot->flags & COMPANION_S3_COTA_SNAPSHOT_FLAG_CONFIRMED) != 0U &&
               snapshot->security_counter == expected->candidate_counter &&
               memcmp(snapshot->image_sha256, expected->candidate_sha256, 32U) == 0 &&
               strcmp(snapshot->version, expected->candidate_version) == 0;
    }
    return !snapshot->candidate_running &&
           (snapshot->flags & COMPANION_S3_COTA_SNAPSHOT_FLAG_CONFIRMED) != 0U &&
           snapshot->security_counter == expected->source_counter &&
           memcmp(snapshot->image_sha256, expected->source_sha256, 32U) == 0 &&
           strcmp(snapshot->version, expected->source_version) == 0;
}

bool companion_s3_cota_u5_snapshot_owner_init(companion_s3_cota_u5_snapshot_owner_t *owner,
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

void companion_s3_cota_u5_snapshot_owner_invalidate(companion_s3_cota_u5_snapshot_owner_t *owner) {
    if (owner == NULL) {
        return;
    }
    owner->pending = false;
    owner->requested = false;
    owner->valid = false;
    owner->diagnostic = COMPANION_S3_COTA_U5_SNAPSHOT_DIAGNOSTIC_NONE;
    owner->peer_error = 0U;
    owner->terminal_attempts = 0U;
    owner->diagnostic_snapshot_version = 0U;
    owner->diagnostic_snapshot_present = false;
    memset(owner->session, 0, sizeof(owner->session));
    memset(&owner->snapshot, 0, sizeof(owner->snapshot));
    memset(&owner->diagnostic_snapshot, 0, sizeof(owner->diagnostic_snapshot));
}

bool companion_s3_cota_u5_snapshot_owner_start(
    companion_s3_cota_u5_snapshot_owner_t *owner,
    const companion_s3_cota_u5_snapshot_expected_t *expected, uint32_t now_ms) {
    uint8_t session[COMPANION_S3_COTA_SESSION_BYTES];
    if (owner == NULL || !owner->initialized || !expected_valid(expected) || owner->pending ||
        !session_allowed(owner, expected) ||
        companion_s3_cota_session_owner_state(owner->session_owner) !=
            COMPANION_S3_COTA_SESSION_ESTABLISHED ||
        !companion_s3_cota_session_owner_get_session(owner->session_owner, session)) {
        return false;
    }
    if (memcmp(owner->session, session, sizeof(session)) != 0 ||
        !expected_equal(&owner->expected, expected)) {
        companion_s3_cota_u5_snapshot_owner_invalidate(owner);
    } else if ((terminal_read_only(expected->phase) && owner->valid) ||
               (expected->phase == COMPANION_S3_COTA_U5_EXPECT_TERMINAL_CONFIRMED &&
                owner->terminal_attempts >= COMPANION_S3_COTA_U5_TERMINAL_MAX_ATTEMPTS) ||
               (owner->requested && (uint32_t)(now_ms - owner->requested_at_ms) <
                                        COMPANION_S3_COTA_U5_SNAPSHOT_PERIOD_MS)) {
        return false;
    }
    if (owner->requested && (uint32_t)(now_ms - owner->requested_at_ms) > (uint32_t)INT32_MAX) {
        companion_s3_cota_u5_snapshot_owner_invalidate(owner);
    }
    owner->sequence = owner->session_owner->next_sequence;
    const bool predecessor = expected->phase == COMPANION_S3_COTA_U5_EXPECT_TRIAL_PREDECESSOR;
    if (!companion_s3_cota_session_owner_request(
            owner->session_owner, COMPANION_S3_COTA_OP_SNAPSHOT, expected->transaction,
            predecessor ? (const uint8_t *)COMPANION_COTA_SUCCESSOR_PREDECESSOR_MARKER : NULL,
            predecessor ? COMPANION_COTA_SUCCESSOR_PREDECESSOR_MARKER_BYTES : 0U,
            owner->timeout_ms)) {
        companion_s3_cota_u5_snapshot_owner_invalidate(owner);
        return false;
    }
    owner->expected = *expected;
    owner->diagnostic = COMPANION_S3_COTA_U5_SNAPSHOT_DIAGNOSTIC_NONE;
    owner->peer_error = 0U;
    memcpy(owner->session, session, sizeof(session));
    owner->requested_at_ms = now_ms;
    owner->requested = true;
    owner->pending = true;
    if (expected->phase == COMPANION_S3_COTA_U5_EXPECT_TERMINAL_CONFIRMED) {
        owner->terminal_attempts++;
    }
    return true;
}

bool companion_s3_cota_u5_snapshot_owner_poll(
    companion_s3_cota_u5_snapshot_owner_t *owner,
    const companion_s3_cota_u5_snapshot_expected_t *expected, uint32_t now_ms) {
    companion_s3_cota_frame_t frame;
    companion_s3_cota_snapshot_t snapshot;
    uint8_t session[COMPANION_S3_COTA_SESSION_BYTES];
    size_t length = 0U;
    if (owner == NULL || !owner->initialized ||
        !companion_s3_cota_session_owner_get_session(owner->session_owner, session) ||
        (owner->requested && memcmp(owner->session, session, sizeof(session)) != 0)) {
        companion_s3_cota_u5_snapshot_owner_invalidate(owner);
        return false;
    }
    if (owner->requested &&
        (!expected_valid(expected) || !expected_equal(&owner->expected, expected))) {
        owner->valid = false;
    }
    if (owner->valid &&
        (uint32_t)(now_ms - owner->received_at_ms) > COMPANION_S3_COTA_U5_SNAPSHOT_FRESH_MS) {
        owner->valid = false;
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
        frame.operation != COMPANION_S3_COTA_OP_SNAPSHOT ||
        frame.transaction != owner->expected.transaction || frame.sequence != owner->sequence ||
        memcmp(frame.session, owner->session, sizeof(owner->session)) != 0) {
        companion_s3_cota_session_owner_invalidate(owner->session_owner);
        companion_s3_cota_u5_snapshot_owner_invalidate(owner);
        owner->diagnostic = COMPANION_S3_COTA_U5_SNAPSHOT_DIAGNOSTIC_RESPONSE_INVALID;
        return false;
    }
    owner->pending = false;
    owner->valid = false;
    if (frame.flags == 3U && frame.payload_length == 2U && frame.payload[1] == 0U &&
        (frame.payload[0] == 1U || frame.payload[0] == 2U || frame.payload[0] == 4U)) {
        owner->diagnostic = COMPANION_S3_COTA_U5_SNAPSHOT_DIAGNOSTIC_PEER_ERROR;
        owner->peer_error = frame.payload[0];
        return true;
    }
    const size_t prefix = owner->expected.phase == COMPANION_S3_COTA_U5_EXPECT_TRIAL_PREDECESSOR
                              ? COMPANION_COTA_SUCCESSOR_PREDECESSOR_MARKER_BYTES
                              : 0U;
    if (frame.flags != 1U || frame.payload_length < prefix ||
        (prefix != 0U &&
         memcmp(frame.payload, COMPANION_COTA_SUCCESSOR_PREDECESSOR_MARKER, prefix) != 0) ||
        !companion_s3_cota_snapshot_decode(frame.payload + prefix, frame.payload_length - prefix,
                                           &snapshot)) {
        companion_s3_cota_session_owner_invalidate(owner->session_owner);
        companion_s3_cota_u5_snapshot_owner_invalidate(owner);
        owner->diagnostic = COMPANION_S3_COTA_U5_SNAPSHOT_DIAGNOSTIC_RESPONSE_INVALID;
        return false;
    }
    const uint8_t *payload = frame.payload + prefix;
    const uint16_t version = (uint16_t)payload[4U] | ((uint16_t)payload[5U] << 8U);
    /* A cached reply to a retried sequence cannot renew the proof's age. */
    const uint32_t proof_at_ms = prefix != 0U ? owner->requested_at_ms : now_ms;
    if ((uint32_t)(now_ms - proof_at_ms) > COMPANION_S3_COTA_U5_SNAPSHOT_FRESH_MS) {
        return true;
    }
    if (expected_valid(expected) && session_allowed(owner, expected) &&
        expected_equal(&owner->expected, expected) &&
        snapshot_matches(expected, &snapshot, version)) {
        owner->snapshot = snapshot;
        owner->received_at_ms = proof_at_ms;
        owner->valid = true;
    } else {
        owner->diagnostic_snapshot = snapshot;
        owner->diagnostic_snapshot_version = version;
        owner->diagnostic_snapshot_present = true;
        owner->diagnostic = COMPANION_S3_COTA_U5_SNAPSHOT_DIAGNOSTIC_SOURCE_MISMATCH;
    }
    return true;
}

bool companion_s3_cota_u5_snapshot_owner_take_diagnostic(
    companion_s3_cota_u5_snapshot_owner_t *owner,
    companion_s3_cota_u5_snapshot_diagnostic_t *diagnostic, uint8_t *peer_error) {
    return companion_s3_cota_u5_snapshot_owner_take_diagnostic_ex(owner, diagnostic, peer_error,
                                                                  NULL, NULL);
}

bool companion_s3_cota_u5_snapshot_owner_take_diagnostic_ex(
    companion_s3_cota_u5_snapshot_owner_t *owner,
    companion_s3_cota_u5_snapshot_diagnostic_t *diagnostic, uint8_t *peer_error,
    companion_s3_cota_snapshot_t *snapshot, uint16_t *snapshot_version) {
    if (owner == NULL || diagnostic == NULL || peer_error == NULL ||
        owner->diagnostic == COMPANION_S3_COTA_U5_SNAPSHOT_DIAGNOSTIC_NONE) {
        return false;
    }
    if (snapshot != NULL) {
        if (owner->diagnostic_snapshot_present) {
            *snapshot = owner->diagnostic_snapshot;
        } else {
            memset(snapshot, 0, sizeof(*snapshot));
        }
    }
    if (snapshot_version != NULL) {
        *snapshot_version =
            owner->diagnostic_snapshot_present ? owner->diagnostic_snapshot_version : 0U;
    }
    *diagnostic = owner->diagnostic;
    *peer_error = owner->peer_error;
    owner->diagnostic = COMPANION_S3_COTA_U5_SNAPSHOT_DIAGNOSTIC_NONE;
    owner->peer_error = 0U;
    owner->diagnostic_snapshot_version = 0U;
    owner->diagnostic_snapshot_present = false;
    memset(&owner->diagnostic_snapshot, 0, sizeof(owner->diagnostic_snapshot));
    return true;
}

bool companion_s3_cota_u5_snapshot_owner_fresh(
    const companion_s3_cota_u5_snapshot_owner_t *owner,
    const companion_s3_cota_u5_snapshot_expected_t *expected, uint32_t now_ms,
    companion_s3_cota_snapshot_t *snapshot, uint32_t *received_at_ms) {
    uint8_t session[COMPANION_S3_COTA_SESSION_BYTES];
    if (owner == NULL || !owner->initialized || !owner->valid || !expected_valid(expected) ||
        !session_allowed(owner, expected) || !expected_equal(&owner->expected, expected) ||
        !companion_s3_cota_session_owner_get_session(owner->session_owner, session) ||
        memcmp(session, owner->session, sizeof(session)) != 0 ||
        (uint32_t)(now_ms - owner->received_at_ms) > COMPANION_S3_COTA_U5_SNAPSHOT_FRESH_MS) {
        return false;
    }
    if (snapshot != NULL) {
        *snapshot = owner->snapshot;
    }
    if (received_at_ms != NULL) {
        *received_at_ms = owner->received_at_ms;
    }
    return true;
}
