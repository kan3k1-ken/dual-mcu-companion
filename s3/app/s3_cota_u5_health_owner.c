#include "s3_cota_u5_health_owner.h"
#include "cota_successor_preparation.h"

#include <limits.h>
#include <string.h>

static uint32_t read32(const uint8_t *bytes) {
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8U) | ((uint32_t)bytes[2] << 16U) |
           ((uint32_t)bytes[3] << 24U);
}

static bool nonzero(const uint8_t *bytes, size_t length) {
    uint8_t value = 0U;
    for (size_t index = 0U; index < length; ++index) {
        value |= bytes[index];
    }
    return value != 0U;
}

static bool expected_valid(const companion_s3_cota_u5_health_expected_t *expected) {
    if (expected == NULL || expected->transaction == 0U ||
        !nonzero(expected->package_sha256, 32U) || !nonzero(expected->image_sha256, 32U)) {
        return false;
    }
    if (nonzero(expected->preparation_sha256, 32U)) {
        return expected->phase == COMPANION_S3_COTA_U5_EXPECT_CANDIDATE &&
               expected->security_counter > expected->rollback_floor &&
               !nonzero(expected->decision_sha256, 32U);
    }
    if (expected->phase == COMPANION_S3_COTA_U5_EXPECT_CONFIRMED) {
        return expected->security_counter == expected->rollback_floor &&
               nonzero(expected->decision_sha256, 32U);
    }
    return (expected->phase == COMPANION_S3_COTA_U5_EXPECT_SOURCE ||
            expected->phase == COMPANION_S3_COTA_U5_EXPECT_CANDIDATE) &&
           expected->security_counter >= expected->rollback_floor &&
           (expected->phase != COMPANION_S3_COTA_U5_EXPECT_CANDIDATE ||
            expected->security_counter > expected->rollback_floor);
}

static bool expected_equal(const companion_s3_cota_u5_health_expected_t *left,
                           const companion_s3_cota_u5_health_expected_t *right) {
    return left != NULL && right != NULL && left->transaction == right->transaction &&
           left->security_counter == right->security_counter &&
           left->rollback_floor == right->rollback_floor && left->phase == right->phase &&
           memcmp(left->package_sha256, right->package_sha256, 32U) == 0 &&
           memcmp(left->image_sha256, right->image_sha256, 32U) == 0 &&
           memcmp(left->decision_sha256, right->decision_sha256, 32U) == 0 &&
           memcmp(left->preparation_sha256, right->preparation_sha256, 32U) == 0;
}

bool companion_s3_cota_u5_health_matches_snapshot(
    const companion_s3_cota_u5_health_expected_t *expected,
    const companion_s3_cota_u5_health_t *health, const companion_s3_cota_snapshot_t *snapshot) {
    const bool candidate =
        expected != NULL && expected->phase == COMPANION_S3_COTA_U5_EXPECT_CANDIDATE;
    if (!expected_valid(expected) || nonzero(expected->preparation_sha256, 32U) || health == NULL ||
        snapshot == NULL || !companion_s3_cota_snapshot_validate(snapshot) ||
        (!candidate && expected->phase != COMPANION_S3_COTA_U5_EXPECT_CONFIRMED &&
         (snapshot->flags & COMPANION_S3_COTA_SNAPSHOT_FLAG_ACTIVE) == 0U) ||
        snapshot->candidate_running != candidate ||
        (expected->phase == COMPANION_S3_COTA_U5_EXPECT_CONFIRMED
             ? (snapshot->active_transaction != 0U &&
                snapshot->active_transaction != expected->transaction)
             : snapshot->active_transaction != expected->transaction) ||
        snapshot->security_counter != expected->security_counter ||
        snapshot->rollback_floor != expected->rollback_floor ||
        health->valid_mask != COMPANION_S3_COTA_U5_HEALTH_FACT_MASK ||
        (health->healthy_mask & ~health->valid_mask) != 0U || health->observed_at_ms == 0U ||
        health->security_counter != expected->security_counter ||
        health->rollback_floor != expected->rollback_floor ||
        (snapshot->active_transaction != 0U &&
         memcmp(snapshot->active_package_sha256, expected->package_sha256, 32U) != 0) ||
        memcmp(snapshot->image_sha256, expected->image_sha256, 32U) != 0 ||
        memcmp(health->package_sha256, expected->package_sha256, 32U) != 0 ||
        memcmp(health->image_sha256, expected->image_sha256, 32U) != 0) {
        return false;
    }
    if (expected->phase == COMPANION_S3_COTA_U5_EXPECT_CONFIRMED) {
        return (snapshot->flags & COMPANION_S3_COTA_SNAPSHOT_FLAG_CONFIRMED) != 0U &&
               (snapshot->flags & COMPANION_S3_COTA_SNAPSHOT_FLAG_DECISION_PRESENT) != 0U &&
               memcmp(snapshot->durable_decision_sha256, expected->decision_sha256, 32U) == 0;
    }
    return candidate ? (snapshot->flags & COMPANION_S3_COTA_SNAPSHOT_FLAG_CONFIRMED) == 0U
                     : (snapshot->flags & COMPANION_S3_COTA_SNAPSHOT_FLAG_CONFIRMED) != 0U;
}

static bool decode_health(const uint8_t *wire, size_t length,
                          companion_s3_cota_u5_health_t *health) {
    companion_s3_cota_u5_health_t decoded;
    if (wire == NULL || health == NULL || length != COMPANION_S3_COTA_U5_HEALTH_BYTES ||
        memcmp(wire, "CHU1", 4U) != 0 || wire[4U] != COMPANION_S3_COTA_U5_HEALTH_SCHEMA ||
        wire[5U] != 0U || wire[6U] != 0U || wire[7U] != 0U) {
        return false;
    }
    decoded.valid_mask = read32(wire + 8U);
    decoded.healthy_mask = read32(wire + 12U);
    decoded.observed_at_ms = read32(wire + 16U);
    decoded.security_counter = read32(wire + 20U);
    decoded.rollback_floor = read32(wire + 24U);
    memcpy(decoded.package_sha256, wire + 28U, 32U);
    memcpy(decoded.image_sha256, wire + 60U, 32U);
    if (decoded.valid_mask != COMPANION_S3_COTA_U5_HEALTH_FACT_MASK ||
        (decoded.healthy_mask & ~decoded.valid_mask) != 0U || decoded.observed_at_ms == 0U ||
        decoded.security_counter < decoded.rollback_floor ||
        !nonzero(decoded.package_sha256, 32U) || !nonzero(decoded.image_sha256, 32U)) {
        return false;
    }
    *health = decoded;
    return true;
}

bool companion_s3_cota_u5_health_owner_init(companion_s3_cota_u5_health_owner_t *owner,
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

void companion_s3_cota_u5_health_owner_invalidate(companion_s3_cota_u5_health_owner_t *owner) {
    if (owner == NULL) {
        return;
    }
    owner->pending = false;
    owner->requested = false;
    owner->valid = false;
    memset(owner->session, 0, sizeof(owner->session));
    memset(&owner->health, 0, sizeof(owner->health));
}

bool companion_s3_cota_u5_health_owner_start(companion_s3_cota_u5_health_owner_t *owner,
                                             const companion_s3_cota_u5_health_expected_t *expected,
                                             uint32_t now_ms) {
    uint8_t session[COMPANION_S3_COTA_SESSION_BYTES];
    if (owner == NULL || !owner->initialized || !expected_valid(expected) || owner->pending ||
        companion_s3_cota_session_owner_state(owner->session_owner) !=
            COMPANION_S3_COTA_SESSION_ESTABLISHED ||
        !companion_s3_cota_session_owner_get_session(owner->session_owner, session)) {
        return false;
    }
    if (memcmp(owner->session, session, sizeof(session)) != 0 ||
        !expected_equal(&owner->expected, expected) ||
        (owner->requested && (uint32_t)(now_ms - owner->requested_at_ms) > (uint32_t)INT32_MAX)) {
        companion_s3_cota_u5_health_owner_invalidate(owner);
    } else if (owner->requested && (uint32_t)(now_ms - owner->requested_at_ms) <
                                       COMPANION_S3_COTA_U5_HEALTH_PERIOD_MS) {
        return false;
    }
    owner->sequence = owner->session_owner->next_sequence;
    uint8_t payload[COMPANION_COTA_SUCCESSOR_PREPARE_WIRE_BYTES] = COMPANION_COTA_SUCCESSOR_HEALTH;
    const bool successor = nonzero(expected->preparation_sha256, 32U);
    if (successor &&
        (!owner->session_owner->authenticated || owner->session_owner->legacy_session)) {
        return false;
    }
    memcpy(payload + 4U, expected->preparation_sha256, 32U);
    if (!companion_s3_cota_session_owner_request(
            owner->session_owner, COMPANION_S3_COTA_OP_HEALTH, expected->transaction,
            successor ? payload : NULL, successor ? sizeof(payload) : 0U, owner->timeout_ms)) {
        companion_s3_cota_u5_health_owner_invalidate(owner);
        return false;
    }
    owner->expected = *expected;
    memcpy(owner->session, session, sizeof(session));
    owner->requested_at_ms = now_ms;
    owner->requested = true;
    owner->pending = true;
    return true;
}

bool companion_s3_cota_u5_health_owner_poll(companion_s3_cota_u5_health_owner_t *owner,
                                            const companion_s3_cota_u5_health_expected_t *expected,
                                            uint32_t now_ms) {
    companion_s3_cota_frame_t frame;
    companion_s3_cota_u5_health_t health;
    uint8_t session[COMPANION_S3_COTA_SESSION_BYTES];
    size_t length = 0U;
    if (owner == NULL || !owner->initialized ||
        !companion_s3_cota_session_owner_get_session(owner->session_owner, session) ||
        (owner->requested && memcmp(owner->session, session, sizeof(session)) != 0)) {
        companion_s3_cota_u5_health_owner_invalidate(owner);
        return false;
    }
    if (!expected_valid(expected) || !expected_equal(&owner->expected, expected) ||
        (owner->valid &&
         (uint32_t)(now_ms - owner->received_at_ms) > COMPANION_S3_COTA_U5_HEALTH_FRESH_MS)) {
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
        frame.operation != COMPANION_S3_COTA_OP_HEALTH ||
        frame.transaction != owner->expected.transaction || frame.sequence != owner->sequence ||
        memcmp(frame.session, owner->session, sizeof(owner->session)) != 0) {
        companion_s3_cota_session_owner_invalidate(owner->session_owner);
        companion_s3_cota_u5_health_owner_invalidate(owner);
        return false;
    }
    owner->pending = false;
    owner->valid = false;
    if (frame.flags == 3U && frame.payload_length == 2U && frame.payload[1] == 0U &&
        (frame.payload[0] == 1U || frame.payload[0] == 2U || frame.payload[0] == 4U)) {
        return true;
    }
    if (frame.flags != 1U || !decode_health(frame.payload, frame.payload_length, &health)) {
        companion_s3_cota_session_owner_invalidate(owner->session_owner);
        companion_s3_cota_u5_health_owner_invalidate(owner);
        return false;
    }
    if (expected_valid(expected) && expected_equal(&owner->expected, expected) &&
        (!nonzero(expected->preparation_sha256, 32U) ||
         (uint32_t)(now_ms - owner->requested_at_ms) <= COMPANION_S3_COTA_U5_HEALTH_FRESH_MS) &&
        health.security_counter == expected->security_counter &&
        health.rollback_floor == expected->rollback_floor &&
        memcmp(health.package_sha256, expected->package_sha256, 32U) == 0 &&
        memcmp(health.image_sha256, expected->image_sha256, 32U) == 0) {
        owner->health = health;
        owner->received_at_ms = now_ms;
        owner->valid = true;
    }
    return true;
}

bool companion_s3_cota_u5_health_owner_fresh(const companion_s3_cota_u5_health_owner_t *owner,
                                             const companion_s3_cota_u5_health_expected_t *expected,
                                             uint32_t now_ms, companion_s3_cota_u5_health_t *health,
                                             uint32_t *received_at_ms) {
    uint8_t session[COMPANION_S3_COTA_SESSION_BYTES];
    if (owner == NULL || !owner->initialized || !owner->valid || !expected_valid(expected) ||
        !expected_equal(&owner->expected, expected) ||
        !companion_s3_cota_session_owner_get_session(owner->session_owner, session) ||
        memcmp(session, owner->session, sizeof(session)) != 0 ||
        (uint32_t)(now_ms - owner->received_at_ms) > COMPANION_S3_COTA_U5_HEALTH_FRESH_MS ||
        (nonzero(expected->preparation_sha256, 32U) &&
         (uint32_t)(now_ms - owner->requested_at_ms) > COMPANION_S3_COTA_U5_HEALTH_FRESH_MS)) {
        return false;
    }
    if (health != NULL) {
        *health = owner->health;
    }
    if (received_at_ms != NULL) {
        *received_at_ms = owner->received_at_ms;
    }
    return true;
}

bool companion_s3_cota_u5_health_owner_facts(
    const companion_s3_cota_u5_health_owner_t *owner,
    const companion_s3_cota_u5_snapshot_owner_t *snapshot_owner,
    const companion_s3_cota_u5_health_expected_t *expected, uint32_t now_ms,
    const companion_s3_cota_u5_snapshot_expected_t *snapshot_expected, bool *stable_power,
    bool *u5_safe, bool *u5_healthy) {
    companion_s3_cota_u5_health_t health;
    companion_s3_cota_snapshot_t snapshot;
    const uint32_t safe_mask =
        COMPANION_S3_COTA_U5_HEALTH_POWER_MASK | COMPANION_S3_COTA_U5_HEALTH_MOTION_MASK;
    if (stable_power == NULL || u5_safe == NULL || u5_healthy == NULL) {
        return false;
    }
    *stable_power = false;
    *u5_safe = false;
    *u5_healthy = false;
    if (owner == NULL || snapshot_owner == NULL || snapshot_expected == NULL ||
        owner->session_owner == NULL || owner->session_owner != snapshot_owner->session_owner ||
        expected == NULL || expected->transaction != snapshot_expected->transaction ||
        expected->phase != snapshot_expected->phase ||
        expected->rollback_floor != snapshot_expected->rollback_floor ||
        memcmp(expected->package_sha256, snapshot_expected->package_sha256, 32U) != 0 ||
        (expected->phase == COMPANION_S3_COTA_U5_EXPECT_SOURCE
             ? (expected->security_counter != snapshot_expected->source_counter ||
                memcmp(expected->image_sha256, snapshot_expected->source_sha256, 32U) != 0)
             : (expected->security_counter != snapshot_expected->candidate_counter ||
                memcmp(expected->image_sha256, snapshot_expected->candidate_sha256, 32U) != 0)) ||
        memcmp(expected->decision_sha256, snapshot_expected->decision_sha256, 32U) != 0 ||
        !companion_s3_cota_u5_health_owner_fresh(owner, expected, now_ms, &health, NULL) ||
        !companion_s3_cota_u5_snapshot_owner_fresh(snapshot_owner, snapshot_expected, now_ms,
                                                   &snapshot, NULL) ||
        !companion_s3_cota_u5_health_matches_snapshot(expected, &health, &snapshot)) {
        return false;
    }
    *stable_power = (health.healthy_mask & COMPANION_S3_COTA_U5_HEALTH_POWER_MASK) != 0U;
    *u5_safe = (health.healthy_mask & safe_mask) == safe_mask;
    *u5_healthy = health.healthy_mask == COMPANION_S3_COTA_U5_HEALTH_FACT_MASK;
    return true;
}

bool companion_s3_cota_u5_health_write_permissions(const companion_s3_cota_u5_health_t *health,
                                                   bool *power_write_permitted,
                                                   bool *safe_write_permitted, bool *u5_healthy) {
    if (power_write_permitted == NULL || safe_write_permitted == NULL || u5_healthy == NULL) {
        return false;
    }
    *power_write_permitted = false;
    *safe_write_permitted = false;
    *u5_healthy = false;
    if (health == NULL || health->valid_mask != COMPANION_S3_COTA_U5_HEALTH_FACT_MASK ||
        (health->healthy_mask & ~health->valid_mask) != 0U || health->observed_at_ms == 0U) {
        return false;
    }
    *u5_healthy = health->healthy_mask == COMPANION_S3_COTA_U5_HEALTH_FACT_MASK;
#if COMPANION_COTA_USB_BOARD_ONLY
    *power_write_permitted = *u5_healthy;
    *safe_write_permitted = *u5_healthy;
#else
    const uint32_t safe_mask =
        COMPANION_S3_COTA_U5_HEALTH_POWER_MASK | COMPANION_S3_COTA_U5_HEALTH_MOTION_MASK;
    *power_write_permitted = (health->healthy_mask & COMPANION_S3_COTA_U5_HEALTH_POWER_MASK) != 0U;
    *safe_write_permitted = (health->healthy_mask & safe_mask) == safe_mask;
#endif
    return true;
}

bool companion_s3_cota_u5_health_owner_write_permissions(
    const companion_s3_cota_u5_health_owner_t *owner,
    const companion_s3_cota_u5_snapshot_owner_t *snapshot_owner,
    const companion_s3_cota_u5_health_expected_t *expected, uint32_t now_ms,
    const companion_s3_cota_u5_snapshot_expected_t *snapshot_expected, bool *power_write_permitted,
    bool *safe_write_permitted, bool *u5_healthy) {
    if (!companion_s3_cota_u5_health_owner_facts(owner, snapshot_owner, expected, now_ms,
                                                 snapshot_expected, power_write_permitted,
                                                 safe_write_permitted, u5_healthy)) {
        return false;
    }
    return companion_s3_cota_u5_health_write_permissions(&owner->health, power_write_permitted,
                                                         safe_write_permitted, u5_healthy);
}
