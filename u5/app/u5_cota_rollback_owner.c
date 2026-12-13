#include "u5_cota_rollback_owner.h"

#include "u5_ota_partitions.h"

#include <limits.h>
#include <string.h>
#include <tinycrypt/constants.h>
#include <tinycrypt/sha256.h>

static uint32_t read32(const uint8_t *bytes) {
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8U) | ((uint32_t)bytes[2] << 16U) |
           ((uint32_t)bytes[3] << 24U);
}

static bool fresh(uint32_t now_ms, uint32_t observed_at_ms) {
    const uint32_t age = now_ms - observed_at_ms;
    return now_ms != 0U && observed_at_ms != 0U && age <= (uint32_t)INT32_MAX &&
           age <= COMPANION_U5_COTA_DECISION_PEER_FRESH_MS;
}

static bool nonzero(const uint8_t *bytes, size_t length) {
    uint8_t value = 0U;
    for (size_t index = 0U; index < length; ++index) {
        value |= bytes[index];
    }
    return value != 0U;
}

static bool admission_matches(const uint8_t body[U5_COTA_ADMIT_BODY_BYTES],
                              const companion_u5_cota_image_identity_t *identity) {
    static const uint8_t domain[] = "COTA-ADMISSION-V1";
    struct tc_sha256_state_struct sha;
    uint8_t binding[32];
    return identity != NULL && identity->image_bytes != 0U &&
           identity->image_bytes <= COMPANION_U5_OTA_SECONDARY_BYTES &&
           identity->security_counter == read32(body + 256U) &&
           memcmp(identity->manifest_sha256, body + 44U, 32U) == 0 &&
           memcmp(identity->image_sha256, body + 176U, 32U) == 0 &&
           tc_sha256_init(&sha) == TC_CRYPTO_SUCCESS &&
           tc_sha256_update(&sha, domain, sizeof(domain)) == TC_CRYPTO_SUCCESS &&
           tc_sha256_update(&sha, body, U5_COTA_ADMIT_BODY_BYTES) == TC_CRYPTO_SUCCESS &&
           tc_sha256_final(binding, &sha) == TC_CRYPTO_SUCCESS &&
           memcmp(binding, identity->admission_sha256, sizeof(binding)) == 0;
}

static bool snapshot_matches(const companion_u5_cota_snapshot_t *snapshot,
                             const uint8_t body[U5_COTA_ADMIT_BODY_BYTES], bool peer, bool source) {
    const uint16_t common =
        COMPANION_U5_COTA_SNAPSHOT_FLAG_VALID | COMPANION_U5_COTA_SNAPSHOT_FLAG_TRUST_PRESENT;
    const size_t counter_offset = source ? (peer ? 244U : 240U) : (peer ? 260U : 256U);
    const size_t image_offset = source ? (peer ? 144U : 112U) : (peer ? 208U : 176U);
    if (snapshot == NULL || !companion_u5_cota_snapshot_validate(snapshot) ||
        (snapshot->flags & common) != common ||
        (snapshot->flags & COMPANION_U5_COTA_SNAPSHOT_FLAG_DECISION_PRESENT) != 0U ||
        snapshot->security_counter != read32(body + counter_offset) ||
        snapshot->rollback_floor != read32(body + (peer ? 252U : 248U)) ||
        snapshot->trust_epoch != read32(body + 76U) ||
        strcmp(snapshot->hardware, peer ? "ESP32-S3-N16R8" : "STM32U575") != 0 ||
        memcmp(snapshot->image_sha256, body + image_offset, 32U) != 0 ||
        memcmp(snapshot->trust_sha256, body + 80U, 32U) != 0) {
        return false;
    }
    if (source) {
        return !snapshot->candidate_running && snapshot->trial_attempts == 0U &&
               (snapshot->flags & COMPANION_U5_COTA_SNAPSHOT_FLAG_CONFIRMED) != 0U &&
               ((snapshot->active_transaction == read32(body + 4U) &&
                 memcmp(snapshot->active_package_sha256, body + 12U, 32U) == 0) ||
                (snapshot->active_transaction == 0U &&
                 (snapshot->flags & COMPANION_U5_COTA_SNAPSHOT_FLAG_ACTIVE) == 0U));
    }
    return snapshot->candidate_running && snapshot->trial_attempts >= 1U &&
           snapshot->trial_attempts <= 3U &&
           (snapshot->flags & COMPANION_U5_COTA_SNAPSHOT_FLAG_CONFIRMED) == 0U &&
           (snapshot->flags & (COMPANION_U5_COTA_SNAPSHOT_FLAG_ACTIVE |
                               COMPANION_U5_COTA_SNAPSHOT_FLAG_CANDIDATE_RUNNING)) ==
               (COMPANION_U5_COTA_SNAPSHOT_FLAG_ACTIVE |
                COMPANION_U5_COTA_SNAPSHOT_FLAG_CANDIDATE_RUNNING) &&
           snapshot->active_transaction == read32(body + 4U) &&
           memcmp(snapshot->active_package_sha256, body + 12U, 32U) == 0;
}

static companion_u5_cota_image_error_t
evidence_matches(const companion_u5_cota_decision_evidence_t *evidence,
                 const uint8_t body[U5_COTA_ADMIT_BODY_BYTES], uint32_t now_ms, bool *source) {
    const companion_u5_cota_health_t *health = evidence->local_health;
    if (read32(body + 240U) != read32(body + 248U) || read32(body + 244U) != read32(body + 252U) ||
        !evidence->peer_response_matched || !evidence->physical_binding_verified ||
        !evidence->release_security_verified ||
        !nonzero(evidence->session, sizeof(evidence->session)) ||
        evidence->peer_snapshot_sequence == 0U ||
        evidence->peer_snapshot_sequence > evidence->outbound_sequence ||
        !fresh(now_ms, evidence->peer_received_at_ms) || health == NULL ||
        !companion_u5_cota_health_validate(health) || !fresh(now_ms, health->observed_at_ms)) {
        return COMPANION_U5_COTA_IMAGE_ERROR_UNAVAILABLE;
    }
#if COMPANION_COTA_USB_BOARD_ONLY == 1
    if (!evidence->usb_board_write_permitted ||
        health->healthy_mask != COMPANION_U5_COTA_HEALTH_FACT_MASK) {
        return COMPANION_U5_COTA_IMAGE_ERROR_SAFETY;
    }
#else
    const uint32_t safety_mask = COMPANION_U5_COTA_HEALTH_POWER | COMPANION_U5_COTA_HEALTH_MOTION;
    if ((health->valid_mask & safety_mask) != safety_mask) {
        return COMPANION_U5_COTA_IMAGE_ERROR_UNAVAILABLE;
    }
    if (!evidence->stable_power_verified ||
        (health->healthy_mask & COMPANION_U5_COTA_HEALTH_POWER) == 0U) {
        return COMPANION_U5_COTA_IMAGE_ERROR_POWER;
    }
    if (!evidence->motion_safe || (health->healthy_mask & COMPANION_U5_COTA_HEALTH_MOTION) == 0U) {
        return COMPANION_U5_COTA_IMAGE_ERROR_SAFETY;
    }
#endif
    *source = snapshot_matches(evidence->local_snapshot, body, false, true);
    if ((!*source && !snapshot_matches(evidence->local_snapshot, body, false, false)) ||
        (!snapshot_matches(evidence->peer_snapshot, body, true, false) &&
         (!*source || !snapshot_matches(evidence->peer_snapshot, body, true, true))) ||
        health->security_counter != evidence->local_snapshot->security_counter ||
        health->rollback_floor != evidence->local_snapshot->rollback_floor ||
        memcmp(health->image_sha256, evidence->local_snapshot->image_sha256, 32U) != 0 ||
        memcmp(health->package_sha256, evidence->local_snapshot->active_package_sha256, 32U) != 0) {
        return COMPANION_U5_COTA_IMAGE_ERROR_BINDING;
    }
    return (companion_u5_cota_image_error_t)0;
}

bool companion_u5_cota_rollback_owner_init(
    companion_u5_cota_rollback_owner_t *owner,
    const companion_u5_cota_rollback_owner_config_t *config) {
    if (owner == NULL || config == NULL || config->admission_storage.read == NULL ||
        config->install_storage.read == NULL || config->install_storage.read_image == NULL ||
        config->install_storage.erase_page == NULL || config->install_storage.program == NULL ||
        config->read_evidence == NULL || config->read_boot == NULL) {
        return false;
    }
    memset(owner, 0, sizeof(*owner));
    owner->config = *config;
    owner->initialized = true;
    return true;
}

void companion_u5_cota_rollback_owner_invalidate(companion_u5_cota_rollback_owner_t *owner) {
    if (owner != NULL && owner->initialized) {
        owner->active = false;
        owner->sealed = false;
        owner->transaction = 0U;
        memset(&owner->recovery, 0, sizeof(owner->recovery));
        memset(&owner->identity, 0, sizeof(owner->identity));
        memset(owner->body, 0, sizeof(owner->body));
        memset(owner->trial_seal, 0, sizeof(owner->trial_seal));
    }
}

/* Re-read the selected and next rotation page plus the record boundary, detecting a
 * rotation, new boot, torn append or authority change after bounded recovery.
 * This owner never writes the trial journal or either image. */
static bool read_seal(companion_u5_cota_rollback_owner_t *owner, uint8_t seal[352]) {
    const companion_u5_cota_install_storage_t *storage = &owner->config.install_storage;
    const companion_u5_cota_install_journal_t *journal = &owner->recovery.selected;
    const uint32_t page_end = journal->page_offset + COMPANION_U5_OTA_FLASH_PAGE_BYTES;
    if (journal->next_record_offset <
            journal->page_offset + COMPANION_U5_COTA_INSTALL_RECORD_OFFSET ||
        journal->next_record_offset > page_end ||
        !storage->read(storage->context, journal->page_offset, seal, 160U) ||
        !storage->read(storage->context,
                       (journal->page_offset + COMPANION_U5_OTA_FLASH_PAGE_BYTES) %
                           COMPANION_U5_COTA_INSTALL_JOURNAL_BYTES,
                       seal + 160U, 160U) ||
        !storage->read(storage->context, journal->next_record_offset - 16U, seal + 320U, 16U)) {
        return false;
    }
    memset(seal + 336U, UINT8_MAX, 16U);
    return journal->next_record_offset == page_end ||
           storage->read(storage->context, journal->next_record_offset, seal + 336U, 16U);
}

void companion_u5_cota_rollback_owner_poll(companion_u5_cota_rollback_owner_t *owner) {
    if (owner == NULL || !owner->initialized || !owner->active) {
        return;
    }
    if (owner->recovery.result == COMPANION_U5_COTA_INSTALL_LOAD_PENDING) {
        (void)companion_u5_cota_install_recovery_step(&owner->recovery);
        return;
    }
    if (owner->recovery.result != COMPANION_U5_COTA_INSTALL_LOAD_VALID) {
        return;
    }
    if (!owner->sealed) {
        owner->sealed = read_seal(owner, owner->trial_seal);
        return;
    }
    (void)owner->config.read_boot(owner->config.boot_context, owner->body, owner->source_running,
                                  true);
}

companion_u5_cota_image_error_t
companion_u5_cota_rollback_owner_prepare(void *context, uint32_t transaction, uint32_t now_ms,
                                         const companion_u5_cota_image_identity_t *identity,
                                         uint8_t *state) {
    companion_u5_cota_rollback_owner_t *owner = context;
    companion_u5_cota_admission_state_t admission = {0};
    companion_u5_cota_decision_evidence_t evidence = {0};
    uint8_t seal[COMPANION_U5_COTA_ROLLBACK_SEAL_BYTES];
    bool source = false;
    companion_u5_cota_image_error_t error;
    if (state != NULL) {
        *state = 0U;
    }
    if (owner == NULL || !owner->initialized || state == NULL || now_ms == 0U ||
        companion_u5_cota_admission_load(&owner->config.admission_storage, &admission) !=
            COMPANION_U5_COTA_ADMISSION_LOAD_VALID ||
        !admission.peripheral_baseline_valid || admission.decision_present) {
        return COMPANION_U5_COTA_IMAGE_ERROR_UNAVAILABLE;
    }
    if (transaction == 0U || read32(admission.body + 4U) != transaction ||
        !admission_matches(admission.body, identity)) {
        return COMPANION_U5_COTA_IMAGE_ERROR_BINDING;
    }
    if (!owner->config.read_evidence(owner->config.evidence_context, transaction, now_ms,
                                     &evidence)) {
        return COMPANION_U5_COTA_IMAGE_ERROR_UNAVAILABLE;
    }
    error = evidence_matches(&evidence, admission.body, now_ms, &source);
    if (error != 0) {
        return error;
    }
    if (!owner->active) {
        owner->identity = *identity;
        memcpy(owner->body, admission.body, sizeof(owner->body));
        owner->transaction = transaction;
        owner->source_running = source;
        owner->active = companion_u5_cota_install_recovery_start(&owner->config.install_storage,
                                                                 &owner->recovery);
        return owner->active ? COMPANION_U5_COTA_IMAGE_ERROR_BUSY
                             : COMPANION_U5_COTA_IMAGE_ERROR_IO;
    }
    if (owner->transaction != transaction ||
        memcmp(owner->body, admission.body, sizeof(owner->body)) != 0 ||
        !companion_u5_cota_image_identity_equal(&owner->identity, identity) ||
        owner->source_running != source) {
        return COMPANION_U5_COTA_IMAGE_ERROR_BINDING;
    }
    if (owner->recovery.result == COMPANION_U5_COTA_INSTALL_LOAD_PENDING) {
        return COMPANION_U5_COTA_IMAGE_ERROR_BUSY;
    }
    const companion_u5_cota_install_journal_t *journal = &owner->recovery.selected;
    if (owner->recovery.result != COMPANION_U5_COTA_INSTALL_LOAD_VALID ||
        journal->transaction != transaction || !journal->finished || !journal->trial_pending ||
        journal->committed_bytes != identity->image_bytes ||
        !companion_u5_cota_image_identity_equal(&journal->identity, identity) ||
        (!source && (journal->trial_attempts == 0U ||
                     journal->trial_attempts != evidence.local_snapshot->trial_attempts))) {
        return COMPANION_U5_COTA_IMAGE_ERROR_DURABILITY;
    }
    if (!owner->sealed) {
        return COMPANION_U5_COTA_IMAGE_ERROR_BUSY;
    }
    if (!read_seal(owner, seal) || memcmp(seal, owner->trial_seal, sizeof(seal)) != 0) {
        return COMPANION_U5_COTA_IMAGE_ERROR_DURABILITY;
    }
    error = owner->config.read_boot(owner->config.boot_context, owner->body, source, false);
    if (error != 0) {
        return error;
    }
    *state = source ? COMPANION_U5_COTA_ROLLBACK_SOURCE_RUNNING
                    : COMPANION_U5_COTA_ROLLBACK_RESET_PENDING;
    return (companion_u5_cota_image_error_t)0;
}
