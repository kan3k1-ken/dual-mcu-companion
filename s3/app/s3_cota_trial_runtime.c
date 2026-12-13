#include "s3_cota_trial_runtime.h"

#include <stddef.h>
#include <string.h>

static bool safe_peer(const companion_s3_cota_trial_facts_t *facts) {
    return facts->security_verified && facts->physical_binding_verified &&
           facts->peer_source_verified && facts->link_healthy && facts->stable_power &&
           facts->u5_safe && facts->peer_healthy;
}

companion_s3_cota_trial_action_t
companion_s3_cota_trial_runtime_poll(companion_s3_cota_trial_runtime_t *runtime,
                                     const companion_joint_ota_t *coordinator,
                                     const companion_s3_cota_trial_facts_t *facts) {
    if (runtime == NULL || coordinator == NULL || facts == NULL || !coordinator->initialized ||
        coordinator->faulted || coordinator->record.transaction_id == 0U ||
        coordinator->record.sequence == UINT32_MAX || !facts->admission_revalidated ||
        !facts->baseline_bound || !facts->decision_checked) {
        return COMPANION_S3_COTA_TRIAL_NO_ACTION;
    }
    if (!runtime->initialized) {
        runtime->initialized = true;
        runtime->transaction = coordinator->record.transaction_id;
        memcpy(runtime->manifest_sha256, coordinator->record.manifest_sha256, 32U);
        runtime->stage = coordinator->record.stage;
        runtime->entered_ms = facts->now_ms;
    }
    if (runtime->transaction != coordinator->record.transaction_id ||
        memcmp(runtime->manifest_sha256, coordinator->record.manifest_sha256, 32U) != 0 ||
        runtime->actuation_attempted || facts->decision_present) {
        return COMPANION_S3_COTA_TRIAL_NO_ACTION;
    }
    if (runtime->stage != coordinator->record.stage) {
        runtime->stage = coordinator->record.stage;
        runtime->entered_ms = facts->now_ms;
    }
    if (coordinator->record.stage >= COMPANION_JOINT_OTA_S3_TRIAL &&
        coordinator->record.stage <= COMPANION_JOINT_OTA_HEALTH) {
        if (facts->running_candidate && facts->boot_is_running &&
            (facts->measured_boots > COMPANION_JOINT_OTA_MAX_BOOTS ||
             facts->measured_boots > coordinator->record.s3_boots + 1U)) {
            /* A missing durable boot or exhausted attempts is not repaired by
             * assuming a single healthy restart. Persist FAIL before recovery. */
            return COMPANION_S3_COTA_TRIAL_RECORD_FAILURE;
        }
        if (facts->running_candidate && facts->boot_is_running && facts->measured_boots != 0U &&
            facts->measured_boots <= COMPANION_JOINT_OTA_MAX_BOOTS &&
            facts->measured_boots == coordinator->record.s3_boots + 1U) {
            return COMPANION_S3_COTA_TRIAL_RECORD_BOOT;
        }
    }
    if (coordinator->record.stage == COMPANION_JOINT_OTA_S3_TRIAL) {
        if (facts->running_source && !facts->boot_is_running &&
            facts->selected_candidate_verified && coordinator->record.s3_boots == 0U &&
            facts->local_healthy && facts->peer_healthy && safe_peer(facts)) {
            return COMPANION_S3_COTA_TRIAL_RESTART_SELECTED;
        }
    }
    if (coordinator->record.stage >= COMPANION_JOINT_OTA_S3_TRIAL &&
        coordinator->record.stage <= COMPANION_JOINT_OTA_HEALTH &&
        (uint32_t)(facts->now_ms - runtime->entered_ms) >=
            COMPANION_S3_COTA_TRIAL_STAGE_TIMEOUT_MS) {
        /* First persist FAIL. Never directly reboot on an elapsed timer. A
         * candidate U5 requires its own rollback owner, not unilateral S3
         * rollback into an unverified mixed pair. */
        return COMPANION_S3_COTA_TRIAL_RECORD_FAILURE;
    }
    if (coordinator->record.stage == COMPANION_JOINT_OTA_ROLLBACK &&
        facts->rollback_floor_verified && !facts->peer_source_verified &&
        facts->peer_candidate_verified && facts->security_verified &&
        facts->physical_binding_verified && facts->link_healthy && facts->stable_power &&
        facts->u5_safe && facts->running_candidate && facts->boot_is_running &&
        facts->rollback_possible && facts->rollback_source_verified) {
        return COMPANION_S3_COTA_TRIAL_ROLLBACK_PEER;
    }
    if (coordinator->record.stage == COMPANION_JOINT_OTA_ROLLBACK &&
        facts->rollback_floor_verified && safe_peer(facts)) {
        if (facts->running_candidate && facts->boot_is_running && facts->rollback_possible &&
            facts->rollback_source_verified) {
            return COMPANION_S3_COTA_TRIAL_ROLLBACK_LOCAL;
        }
        if (facts->running_source && facts->boot_is_running && facts->local_healthy &&
            facts->peer_healthy) {
            return COMPANION_S3_COTA_TRIAL_OLD_PAIR_READY;
        }
    }
    return COMPANION_S3_COTA_TRIAL_NO_ACTION;
}

void companion_s3_cota_trial_runtime_mark_attempted(companion_s3_cota_trial_runtime_t *runtime) {
    if (runtime != NULL && runtime->initialized) {
        runtime->actuation_attempted = true;
    }
}
