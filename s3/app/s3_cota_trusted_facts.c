#include "s3_cota_trusted_facts.h"

#include <string.h>

static bool nonzero(const uint8_t *bytes, size_t length) {
    uint8_t value = 0U;
    if (bytes == NULL) {
        return false;
    }
    for (size_t index = 0U; index < length; ++index) {
        value |= bytes[index];
    }
    return value != 0U;
}

static bool copy_string(char destination[COMPANION_S3_COTA_SNAPSHOT_STRING_BYTES],
                        const char *source) {
    size_t length;
    if (source == NULL) {
        return false;
    }
    length = strlen(source);
    if (length == 0U || length >= COMPANION_S3_COTA_SNAPSHOT_STRING_BYTES) {
        return false;
    }
    memcpy(destination, source, length + 1U);
    return true;
}

bool companion_s3_cota_trusted_facts_build(const companion_s3_cota_trusted_facts_t *facts,
                                           companion_s3_cota_snapshot_t *snapshot) {
    uint16_t flags;
    if (facts == NULL || snapshot == NULL || !facts->secure_boot_enabled ||
        !facts->flash_encryption_enabled || !facts->flash_encryption_release ||
        facts->boot_slot > 1U || facts->security_counter < facts->rollback_floor ||
        facts->observed_timestamp_ms == 0U || (facts->confirmed == facts->candidate_running) ||
        (!facts->confirmed && !facts->candidate_running) ||
        (facts->candidate_running &&
         (!facts->active || facts->trial_attempts == 0U || facts->trial_attempts > 3U)) ||
        !nonzero(facts->image_sha256, 32U) || !nonzero(facts->trust_sha256, 32U) ||
        (facts->decision_present != nonzero(facts->durable_decision_sha256, 32U)) ||
        (facts->active != (facts->active_transaction != 0U)) ||
        (facts->active && !nonzero(facts->active_package_sha256, 32U)) ||
        (!facts->active && nonzero(facts->active_package_sha256, 32U))) {
        return false;
    }
    memset(snapshot, 0, sizeof(*snapshot));
    flags = COMPANION_S3_COTA_SNAPSHOT_FLAG_VALID | COMPANION_S3_COTA_SNAPSHOT_FLAG_TRUST_PRESENT;
    if (facts->confirmed) {
        flags |= COMPANION_S3_COTA_SNAPSHOT_FLAG_CONFIRMED;
    }
    if (facts->candidate_running) {
        flags |= COMPANION_S3_COTA_SNAPSHOT_FLAG_CANDIDATE_RUNNING;
    }
    if (facts->decision_present) {
        flags |= COMPANION_S3_COTA_SNAPSHOT_FLAG_DECISION_PRESENT;
    }
    if (facts->active) {
        flags |= COMPANION_S3_COTA_SNAPSHOT_FLAG_ACTIVE;
    }
    snapshot->flags = flags;
    snapshot->boot_slot = facts->boot_slot;
    snapshot->trial_attempts = facts->trial_attempts;
    snapshot->candidate_running = facts->candidate_running;
    snapshot->security_counter = facts->security_counter;
    snapshot->rollback_floor = facts->rollback_floor;
    snapshot->trust_epoch = facts->trust_epoch;
    snapshot->active_transaction = facts->active_transaction;
    snapshot->observed_timestamp_ms = facts->observed_timestamp_ms;
    memcpy(snapshot->image_sha256, facts->image_sha256, 32U);
    memcpy(snapshot->trust_sha256, facts->trust_sha256, 32U);
    if (facts->active) {
        memcpy(snapshot->active_package_sha256, facts->active_package_sha256, 32U);
    }
    memcpy(snapshot->durable_decision_sha256, facts->durable_decision_sha256, 32U);
    if (!copy_string(snapshot->hardware, facts->hardware) ||
        !copy_string(snapshot->version, facts->version)) {
        memset(snapshot, 0, sizeof(*snapshot));
        return false;
    }
    return companion_s3_cota_snapshot_validate(snapshot);
}
