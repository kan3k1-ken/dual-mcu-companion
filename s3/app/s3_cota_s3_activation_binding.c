#include "s3_cota_s3_activation_binding.h"

#include <string.h>

bool companion_s3_cota_s3_boot_event(const companion_joint_ota_t *coordinator,
                                     const companion_s3_cota_s3_activation_facts_t *facts,
                                     companion_joint_ota_event_t *event) {
    if (coordinator == NULL || facts == NULL || event == NULL || !coordinator->initialized ||
        coordinator->faulted || coordinator->record.stage != COMPANION_JOINT_OTA_S3_TRIAL ||
        coordinator->record.transaction_id == 0U || coordinator->record.sequence == UINT32_MAX ||
        facts->transaction_id != coordinator->record.transaction_id || !facts->candidate_staged ||
        !facts->physical_binding_verified || !facts->stable_power || !facts->u5_safe ||
        !facts->s3_candidate_verified || !facts->transitional_pair_verified ||
        !facts->link_healthy) {
        return false;
    }
    memset(event, 0, sizeof(*event));
    event->transaction_id = coordinator->record.transaction_id;
    event->sequence = coordinator->record.sequence + 1U;
    event->now_ms = facts->now_ms;
    event->kind = COMPANION_JOINT_OTA_S3_BOOT;
    event->authorized = true;
    event->u5_safe = facts->u5_safe;
    event->stable_power = facts->stable_power;
    event->s3_candidate_verified = facts->s3_candidate_verified;
    event->transitional_pair_verified = facts->transitional_pair_verified;
    event->link_healthy = facts->link_healthy;
    return true;
}
