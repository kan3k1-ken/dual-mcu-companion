#include "s3_cota_u5_staged_binding.h"

#include <string.h>

bool companion_s3_cota_u5_staged_event(const companion_joint_ota_t *coordinator,
                                       const companion_s3_cota_image_sender_t *sender,
                                       const companion_s3_cota_u5_staged_facts_t *facts,
                                       companion_joint_ota_event_t *event) {
    if (coordinator == NULL || sender == NULL || facts == NULL || event == NULL ||
        !coordinator->initialized || coordinator->faulted || !sender->initialized ||
        companion_s3_cota_image_sender_state(sender) != COMPANION_S3_COTA_IMAGE_SENDER_READY ||
        coordinator->record.stage != COMPANION_JOINT_OTA_U5_TRANSFER ||
        coordinator->record.transaction_id == 0U ||
        facts->transaction_id != coordinator->record.transaction_id ||
        !facts->session_established || !facts->manifest_matches || !facts->s3_candidate_verified ||
        !facts->u5_candidate_verified || !facts->transitional_pair_verified ||
        !facts->link_healthy || !facts->stable_power || !facts->u5_safe ||
        companion_s3_cota_image_sender_committed_bytes(sender) != sender->identity.image_bytes) {
        return false;
    }
    memset(event, 0, sizeof(*event));
    event->transaction_id = coordinator->record.transaction_id;
    event->sequence = coordinator->record.sequence + 1U;
    event->now_ms = facts->now_ms;
    event->kind = COMPANION_JOINT_OTA_U5_STAGED;
    event->authorized = true;
    event->u5_safe = facts->u5_safe;
    event->stable_power = facts->stable_power;
    event->s3_candidate_verified = facts->s3_candidate_verified;
    event->u5_candidate_verified = facts->u5_candidate_verified;
    event->transitional_pair_verified = facts->transitional_pair_verified;
    event->link_healthy = facts->link_healthy;
    return true;
}
