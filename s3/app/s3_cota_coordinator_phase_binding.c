#include "s3_cota_coordinator_phase_binding.h"

#include <string.h>

static bool common(const companion_joint_ota_t *coordinator,
                   const companion_s3_cota_coordinator_facts_t *facts,
                   companion_joint_ota_event_t *event) {
    if (coordinator == NULL || facts == NULL || event == NULL || !coordinator->initialized ||
        coordinator->faulted || coordinator->record.transaction_id == 0U ||
        coordinator->record.sequence == UINT32_MAX ||
        facts->transaction_id != coordinator->record.transaction_id) {
        return false;
    }
    memset(event, 0, sizeof(*event));
    event->transaction_id = coordinator->record.transaction_id;
    event->sequence = coordinator->record.sequence + 1U;
    event->now_ms = facts->now_ms;
    event->authorized = facts->authorized;
    event->u5_safe = facts->u5_safe;
    event->stable_power = facts->stable_power;
    event->old_pair_verified = facts->old_pair_verified;
    event->s3_candidate_verified = facts->s3_candidate_verified;
    event->u5_candidate_verified = facts->u5_candidate_verified;
    event->transitional_pair_verified = facts->transitional_pair_verified;
    event->s3_healthy = facts->s3_healthy;
    event->u5_healthy = facts->u5_healthy;
    event->link_healthy = facts->link_healthy;
    return true;
}

bool companion_s3_cota_install_event(const companion_joint_ota_t *coordinator,
                                     const companion_s3_cota_coordinator_facts_t *facts,
                                     companion_joint_ota_event_t *event) {
    if (coordinator == NULL || coordinator->record.stage != COMPANION_JOINT_OTA_VERIFIED ||
        !common(coordinator, facts, event) || !facts->authorized || !facts->u5_safe ||
        !facts->old_pair_verified || !facts->s3_candidate_verified ||
        !facts->u5_candidate_verified) {
        return false;
    }
    event->kind = COMPANION_JOINT_OTA_INSTALL;
    return true;
}

bool companion_s3_cota_power_ready_event(const companion_joint_ota_t *coordinator,
                                         const companion_s3_cota_coordinator_facts_t *facts,
                                         companion_joint_ota_event_t *event) {
    if (coordinator == NULL || coordinator->record.stage != COMPANION_JOINT_OTA_WAIT_POWER ||
        !common(coordinator, facts, event) || !facts->authorized || !facts->u5_safe ||
        !facts->stable_power || !facts->old_pair_verified || !facts->s3_candidate_verified ||
        !facts->u5_candidate_verified) {
        return false;
    }
    event->kind = COMPANION_JOINT_OTA_POWER_READY;
    return true;
}

bool companion_s3_cota_s3_ready_event(const companion_joint_ota_t *coordinator,
                                      const companion_s3_cota_coordinator_facts_t *facts,
                                      companion_joint_ota_event_t *event) {
    if (coordinator == NULL || coordinator->record.stage != COMPANION_JOINT_OTA_S3_TRIAL ||
        coordinator->record.s3_boots == 0U || !common(coordinator, facts, event) ||
        !facts->authorized || !facts->u5_safe || !facts->stable_power ||
        !facts->s3_candidate_verified || !facts->u5_candidate_verified ||
        !facts->transitional_pair_verified || !facts->s3_healthy || !facts->u5_healthy ||
        !facts->link_healthy) {
        return false;
    }
    event->kind = COMPANION_JOINT_OTA_S3_READY;
    return true;
}
