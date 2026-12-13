#include "s3_cota_u5_trial_ready_binding.h"

#include <string.h>

static bool common_boot(const companion_joint_ota_t *coordinator,
                        const companion_s3_cota_u5_trial_ready_facts_t *facts,
                        companion_joint_ota_event_t *event) {
    if (coordinator == NULL || facts == NULL || event == NULL || !coordinator->initialized ||
        coordinator->faulted || coordinator->record.transaction_id == 0U ||
        coordinator->record.sequence == UINT32_MAX ||
        facts->transaction_id != coordinator->record.transaction_id || !facts->authorized ||
        !facts->session_established || !facts->response_received ||
        !facts->response_identity_matches || !facts->s3_candidate_verified ||
        !facts->u5_candidate_verified || !facts->link_healthy || !facts->stable_power ||
        !facts->u5_safe) {
        return false;
    }
    memset(event, 0, sizeof(*event));
    event->transaction_id = coordinator->record.transaction_id;
    event->sequence = coordinator->record.sequence + 1U;
    event->now_ms = facts->now_ms;
    event->authorized = true;
    event->u5_safe = facts->u5_safe;
    event->stable_power = facts->stable_power;
    event->s3_candidate_verified = facts->s3_candidate_verified;
    event->u5_candidate_verified = facts->u5_candidate_verified;
    event->new_pair_verified = facts->new_pair_verified;
    event->s3_healthy = facts->s3_healthy;
    event->u5_healthy = facts->u5_healthy;
    event->link_healthy = facts->link_healthy;
    return true;
}

bool companion_s3_cota_u5_boot_event(const companion_joint_ota_t *coordinator,
                                     const companion_s3_cota_u5_trial_ready_facts_t *facts,
                                     companion_joint_ota_event_t *event) {
    if (coordinator == NULL || coordinator->record.stage != COMPANION_JOINT_OTA_U5_TRIAL ||
        coordinator->record.u5_boots > COMPANION_JOINT_OTA_MAX_BOOTS ||
        !common_boot(coordinator, facts, event)) {
        return false;
    }
    event->kind = COMPANION_JOINT_OTA_U5_BOOT;
    return true;
}

bool companion_s3_cota_u5_ready_event(const companion_joint_ota_t *coordinator,
                                      const companion_s3_cota_u5_trial_ready_facts_t *facts,
                                      companion_joint_ota_event_t *event) {
    if (coordinator == NULL || coordinator->record.stage != COMPANION_JOINT_OTA_U5_TRIAL ||
        coordinator->record.u5_boots == 0U || !common_boot(coordinator, facts, event) ||
        !facts->u5_candidate_running || !facts->new_pair_verified || !facts->s3_healthy ||
        !facts->u5_healthy) {
        return false;
    }
    event->kind = COMPANION_JOINT_OTA_U5_READY;
    return true;
}
