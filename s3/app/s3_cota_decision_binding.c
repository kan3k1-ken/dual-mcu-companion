#include "s3_cota_decision_binding.h"

#include <string.h>

static uint32_t read32(const uint8_t *bytes) {
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8U) | ((uint32_t)bytes[2] << 16U) |
           ((uint32_t)bytes[3] << 24U);
}

static bool fresh(uint32_t now_ms, uint32_t observed_at_ms) {
    const uint32_t age = now_ms - observed_at_ms;
    return observed_at_ms != 0U && (int32_t)age >= 0 &&
           age <= COMPANION_JOINT_OTA_MAX_HEALTH_GAP_MS;
}

static bool exact_pair(const companion_joint_ota_t *coordinator, const uint8_t expected[264],
                       const companion_s3_cota_decision_facts_t *facts) {
    return expected != NULL && facts != NULL &&
           companion_s3_cota_decision_body_validate(expected) &&
           read32(expected + 4U) == coordinator->record.transaction_id &&
           memcmp(expected + 44U, coordinator->record.manifest_sha256, 32U) == 0 &&
           facts->admission_revalidated && facts->session_established &&
           facts->physical_binding_verified && facts->security_facts_verified &&
           facts->s3_candidate_running && facts->u5_candidate_running && facts->new_pair_verified &&
           facts->s3_healthy && facts->u5_healthy && facts->link_healthy && facts->stable_power &&
           facts->u5_safe && fresh(facts->now_ms, facts->local_observed_at_ms) &&
           fresh(facts->now_ms, facts->peer_observed_at_ms) &&
           memcmp(facts->u5_image_sha256, expected + 176U, 32U) == 0 &&
           memcmp(facts->s3_image_sha256, expected + 208U, 32U) == 0 &&
           facts->u5_security_counter == read32(expected + 256U) &&
           facts->s3_security_counter == read32(expected + 260U);
}

bool companion_s3_cota_health_sample_event(
    const companion_joint_ota_t *coordinator,
    const uint8_t expected[COMPANION_S3_COTA_DECISION_BODY_BYTES],
    const companion_s3_cota_decision_facts_t *facts, companion_joint_ota_event_t *event) {
    bool healthy;
    if (coordinator == NULL || facts == NULL || event == NULL || !coordinator->initialized ||
        coordinator->faulted ||
        (coordinator->record.stage != COMPANION_JOINT_OTA_HEALTH &&
         coordinator->record.stage != COMPANION_JOINT_OTA_CONFIRM &&
         coordinator->record.stage != COMPANION_JOINT_OTA_CONFIRM_RECOVERY) ||
        coordinator->record.sequence == UINT32_MAX) {
        return false;
    }
    healthy = exact_pair(coordinator, expected, facts);
    *event = (companion_joint_ota_event_t){
        .transaction_id = coordinator->record.transaction_id,
        .sequence = coordinator->record.sequence + 1U,
        .now_ms = facts->now_ms,
        .kind = COMPANION_JOINT_OTA_HEALTH_SAMPLE,
        .new_pair_verified = healthy,
        .s3_candidate_verified = healthy,
        .u5_candidate_verified = healthy,
        .s3_healthy = healthy,
        .u5_healthy = healthy,
        .link_healthy = healthy,
        .stable_power = healthy,
        .u5_safe = healthy,
    };
    return true;
}

bool companion_s3_cota_decision_authorized(
    const companion_joint_ota_t *coordinator,
    const uint8_t expected[COMPANION_S3_COTA_DECISION_BODY_BYTES],
    const uint8_t proposed[COMPANION_S3_COTA_DECISION_BODY_BYTES],
    const companion_s3_cota_decision_snapshot_t *current,
    const companion_s3_cota_decision_facts_t *facts) {
    uint32_t window_age;
    if (coordinator == NULL || expected == NULL || proposed == NULL || current == NULL ||
        facts == NULL || !coordinator->initialized || coordinator->faulted ||
        (coordinator->record.stage != COMPANION_JOINT_OTA_CONFIRM &&
         coordinator->record.stage != COMPANION_JOINT_OTA_CONFIRM_RECOVERY) ||
        !coordinator->health_active || !companion_s3_cota_decision_body_validate(expected) ||
        memcmp(expected, proposed, COMPANION_S3_COTA_DECISION_BODY_BYTES) != 0 ||
        (current->present &&
         memcmp(current->body, proposed, COMPANION_S3_COTA_DECISION_BODY_BYTES) != 0) ||
        !exact_pair(coordinator, proposed, facts) ||
        !fresh(facts->now_ms, coordinator->last_health_ms)) {
        return false;
    }
    window_age = facts->now_ms - coordinator->healthy_since_ms;
    return (int32_t)window_age >= 0 && window_age >= COMPANION_JOINT_OTA_HEALTH_MS;
}

bool companion_s3_cota_local_confirmation_authorized(
    const companion_joint_ota_t *coordinator,
    const uint8_t expected[COMPANION_S3_COTA_DECISION_BODY_BYTES],
    const companion_s3_cota_decision_snapshot_t *current,
    const companion_s3_cota_decision_facts_t *facts, bool peer_decision_proven) {
    return coordinator != NULL && coordinator->record.sequence != UINT32_MAX &&
           peer_decision_proven && current != NULL && current->present &&
           companion_s3_cota_decision_authorized(coordinator, expected, expected, current, facts);
}
