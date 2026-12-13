#include "s3_cota_pair_finalization.h"

#include <limits.h>
#include <string.h>

static uint32_t read32(const uint8_t *bytes) {
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8U) | ((uint32_t)bytes[2] << 16U) |
           ((uint32_t)bytes[3] << 24U);
}

static bool nonzero(const uint8_t *bytes, size_t length) {
    uint8_t combined = 0U;
    for (size_t index = 0U; index < length; ++index) {
        combined |= bytes[index];
    }
    return combined != 0U;
}

static bool fresh(uint32_t now_ms, uint32_t observed_ms) {
    const uint32_t age = now_ms - observed_ms;
    return observed_ms != 0U && (int32_t)age >= 0 && age <= COMPANION_S3_COTA_U5_SNAPSHOT_FRESH_MS;
}

bool companion_s3_cota_pair_finalization_proven(
    const companion_joint_ota_t *coordinator,
    const uint8_t decision_body[COMPANION_S3_COTA_DECISION_BODY_BYTES],
    const uint8_t decision_sha256[32], const companion_s3_cota_pair_finalization_facts_t *facts,
    bool require_s3_floor_target) {
    const companion_s3_cota_snapshot_t *snapshot;
    const companion_s3_cota_u5_health_t *health;
    uint32_t transaction;
    uint32_t target_u5_counter;
    uint32_t target_s3_counter;
    uint32_t target_u5_floor;
    uint32_t target_s3_floor;
    bool active;

    if (coordinator == NULL || decision_body == NULL || decision_sha256 == NULL || facts == NULL ||
        !coordinator->initialized || coordinator->faulted ||
        coordinator->record.stage != COMPANION_JOINT_OTA_CONFIRM_RECOVERY ||
        !companion_s3_cota_decision_body_validate(decision_body) ||
        !nonzero(decision_sha256, 32U) || !facts->decision_readback_verified ||
        !facts->snapshot_owner_verified || !facts->s3_confirmed || !facts->s3_healthy ||
        !facts->physical_binding_verified || !facts->security_facts_verified ||
        !facts->stable_power || !facts->u5_safe ||
        !fresh(facts->now_ms, facts->snapshot_received_ms) ||
        !fresh(facts->now_ms, facts->health_received_ms) ||
        !fresh(facts->now_ms, facts->s3_observed_ms)) {
        return false;
    }

    transaction = read32(decision_body + 4U);
    target_u5_counter = read32(decision_body + 256U);
    target_s3_counter = read32(decision_body + 260U);
    target_u5_floor = target_u5_counter;
    target_s3_floor = target_s3_counter;
    if (transaction != coordinator->record.transaction_id ||
        memcmp(decision_body + 44U, coordinator->record.manifest_sha256, 32U) != 0 ||
        facts->s3_counter != target_s3_counter ||
        facts->trust_epoch != read32(decision_body + 76U) ||
        memcmp(facts->s3_image_sha256, decision_body + 208U, 32U) != 0) {
        return false;
    }

    snapshot = &facts->u5_snapshot;
    health = &facts->u5_health;
    active = snapshot->active_transaction == transaction;
    if (!companion_s3_cota_snapshot_validate(snapshot) ||
        (snapshot->flags & (COMPANION_S3_COTA_SNAPSHOT_FLAG_CONFIRMED |
                            COMPANION_S3_COTA_SNAPSHOT_FLAG_TRUST_PRESENT |
                            COMPANION_S3_COTA_SNAPSHOT_FLAG_DECISION_PRESENT)) !=
            (COMPANION_S3_COTA_SNAPSHOT_FLAG_CONFIRMED |
             COMPANION_S3_COTA_SNAPSHOT_FLAG_TRUST_PRESENT |
             COMPANION_S3_COTA_SNAPSHOT_FLAG_DECISION_PRESENT) ||
        snapshot->candidate_running || snapshot->security_counter != target_u5_counter ||
        snapshot->rollback_floor != target_u5_floor ||
        snapshot->trust_epoch != facts->trust_epoch ||
        snapshot->active_transaction != (active ? transaction : 0U) ||
        (snapshot->active_transaction != 0U && snapshot->active_transaction != transaction) ||
        memcmp(snapshot->image_sha256, decision_body + 176U, 32U) != 0 ||
        memcmp(snapshot->trust_sha256, decision_body + 80U, 32U) != 0 ||
        memcmp(snapshot->durable_decision_sha256, decision_sha256, 32U) != 0 ||
        (active ? memcmp(snapshot->active_package_sha256, decision_body + 12U, 32U) != 0
                : nonzero(snapshot->active_package_sha256, 32U))) {
        return false;
    }

    return health->valid_mask == COMPANION_S3_COTA_U5_HEALTH_FACT_MASK &&
           health->healthy_mask == COMPANION_S3_COTA_U5_HEALTH_FACT_MASK &&
           health->observed_at_ms != 0U && health->security_counter == target_u5_counter &&
           health->rollback_floor == target_u5_floor &&
           memcmp(health->package_sha256, decision_body + 12U, 32U) == 0 &&
           memcmp(health->image_sha256, decision_body + 176U, 32U) == 0 &&
           (require_s3_floor_target ? facts->s3_floor == target_s3_floor
                                    : facts->s3_floor == read32(decision_body + 252U) ||
                                          facts->s3_floor == target_s3_floor);
}

bool companion_s3_cota_pair_finalization_event(
    const companion_joint_ota_t *coordinator,
    const uint8_t decision_body[COMPANION_S3_COTA_DECISION_BODY_BYTES],
    const uint8_t decision_sha256[32], const companion_s3_cota_pair_finalization_facts_t *facts,
    companion_joint_ota_event_t *event) {
    if (coordinator == NULL || facts == NULL || event == NULL ||
        coordinator->record.sequence == UINT32_MAX ||
        !companion_s3_cota_pair_finalization_proven(coordinator, decision_body, decision_sha256,
                                                    facts, true)) {
        return false;
    }
    *event = (companion_joint_ota_event_t){
        .transaction_id = coordinator->record.transaction_id,
        .sequence = coordinator->record.sequence + 1U,
        .now_ms = facts->now_ms,
        .kind = COMPANION_JOINT_OTA_HEALTH_SAMPLE,
        .new_pair_verified = true,
        .s3_healthy = true,
        .u5_healthy = true,
        .link_healthy = true,
        .stable_power = true,
        .u5_safe = true,
        .s3_confirmed = true,
        .u5_confirmed = true,
        .exact_decision = true,
        .s3_floor_reconciled = true,
        .u5_floor_reconciled = true,
    };
    return true;
}

bool companion_s3_cota_pair_finalization_floor_authorized(
    const companion_joint_ota_t *coordinator,
    const uint8_t decision_body[COMPANION_S3_COTA_DECISION_BODY_BYTES],
    const uint8_t decision_sha256[32], const companion_s3_cota_pair_finalization_facts_t *facts,
    const companion_s3_cota_floor_record_t *current, const companion_s3_cota_floor_record_t *next) {
    const uint32_t old_floor = decision_body == NULL ? 0U : read32(decision_body + 252U);
    const uint32_t target_floor = decision_body == NULL ? 0U : read32(decision_body + 260U);
    if (coordinator == NULL || decision_body == NULL || current == NULL || next == NULL ||
        decision_sha256 == NULL) {
        return false;
    }
    const bool advancing = current->floor == old_floor &&
                           current->transaction_id < coordinator->record.transaction_id &&
                           next->floor == target_floor && next->previous_floor == old_floor &&
                           next->transaction_id == coordinator->record.transaction_id &&
                           current->generation != UINT32_MAX &&
                           next->generation == current->generation + 1U;
    const bool idempotent =
        current->floor == target_floor && current->previous_floor == old_floor &&
        current->transaction_id == coordinator->record.transaction_id &&
        next->floor == current->floor && next->generation == current->generation;
    return (advancing || idempotent) && facts != NULL && facts->s3_floor == current->floor &&
           memcmp(next->decision_sha256, decision_sha256, 32U) == 0 &&
           companion_s3_cota_pair_finalization_proven(coordinator, decision_body, decision_sha256,
                                                      facts, false);
}
