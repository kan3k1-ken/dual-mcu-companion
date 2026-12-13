#include "u5_cota_install_owner.h"

#include "u5_ota_partitions.h"

#include <string.h>

enum {
    COTA_OPERATION_IMAGE_BEGIN = 5U,
    COTA_OPERATION_IMAGE_WRITE = 6U,
    COTA_OPERATION_IMAGE_FINISH = 7U,
    COTA_OPERATION_TRIAL = 8U,
};

static bool facts_ready(const companion_u5_cota_install_owner_t *owner) {
    return owner != NULL && owner->config.stable_power != NULL && owner->config.safety_ok != NULL &&
           owner->config.stable_power(owner->config.context) &&
           owner->config.safety_ok(owner->config.context);
}

static bool effect_allowed(companion_u5_cota_install_owner_t *owner) {
    if (owner == NULL || !owner->initialized || owner->state == COMPANION_U5_COTA_INSTALL_FAULT) {
        return false;
    }
    if (!facts_ready(owner)) {
        owner->state = COMPANION_U5_COTA_INSTALL_FAULT;
        return false;
    }
    return true;
}

static bool guarded_journal_read(void *context, uint32_t offset, uint8_t *bytes, size_t length) {
    companion_u5_cota_install_owner_t *owner = context;
    return owner->config.journal_storage.read(owner->config.journal_storage.context, offset, bytes,
                                              length);
}

static bool guarded_image_read(void *context, uint32_t offset, uint8_t *bytes, size_t length) {
    companion_u5_cota_install_owner_t *owner = context;
    return owner->config.journal_storage.read_image(owner->config.journal_storage.context, offset,
                                                    bytes, length);
}

static bool guarded_journal_erase(void *context, uint32_t offset) {
    companion_u5_cota_install_owner_t *owner = context;
    return effect_allowed(owner) &&
           owner->config.journal_storage.erase_page(owner->config.journal_storage.context,
                                                    offset) &&
           effect_allowed(owner);
}

static bool guarded_journal_program(void *context, uint32_t offset, const uint8_t *bytes,
                                    size_t length) {
    companion_u5_cota_install_owner_t *owner = context;
    return effect_allowed(owner) &&
           owner->config.journal_storage.program(owner->config.journal_storage.context, offset,
                                                 bytes, length) &&
           effect_allowed(owner);
}

static bool guarded_staging_read(void *context, uint32_t address, uint8_t *bytes, size_t length) {
    companion_u5_cota_install_owner_t *owner = context;
    return owner->config.staging_backend.read(owner->config.staging_backend.context, address, bytes,
                                              length);
}

static bool guarded_staging_erase(void *context, uint32_t address, uint32_t bytes) {
    companion_u5_cota_install_owner_t *owner = context;
    return effect_allowed(owner) &&
           owner->config.staging_backend.erase(owner->config.staging_backend.context, address,
                                               bytes) &&
           effect_allowed(owner);
}

static bool guarded_staging_write(void *context, uint32_t address, const uint8_t *bytes,
                                  size_t length) {
    companion_u5_cota_install_owner_t *owner = context;
    return effect_allowed(owner) &&
           owner->config.staging_backend.write(owner->config.staging_backend.context, address,
                                               bytes, length) &&
           effect_allowed(owner);
}

static bool exact_admission(const companion_u5_cota_install_owner_t *owner, uint32_t transaction,
                            const companion_u5_cota_image_identity_t *identity) {
    return owner != NULL && owner->admission_bound && transaction != 0U &&
           transaction == owner->admitted_transaction &&
           companion_u5_cota_image_identity_equal(identity, &owner->admitted_identity);
}

static bool exact_transaction(const companion_u5_cota_install_owner_t *owner,
                              uint32_t transaction) {
    return owner != NULL && owner->admission_bound && transaction != 0U &&
           transaction == owner->admitted_transaction;
}

static void set_error(companion_u5_cota_image_error_t error, uint8_t *response,
                      size_t *response_length, uint8_t *response_flags) {
    companion_u5_cota_image_error_encode(error, response);
    *response_length = 2U;
    *response_flags = 3U;
}

static void set_fact_error(const companion_u5_cota_install_owner_t *owner, uint8_t *response,
                           size_t *response_length, uint8_t *response_flags) {
    set_error(owner->config.stable_power(owner->config.context)
                  ? COMPANION_U5_COTA_IMAGE_ERROR_SAFETY
                  : COMPANION_U5_COTA_IMAGE_ERROR_POWER,
              response, response_length, response_flags);
}

static bool recover_existing(companion_u5_cota_install_owner_t *owner) {
    const companion_u5_cota_install_load_result_t result =
        companion_u5_cota_install_recovery_step(&owner->recovery);
    companion_u5_cota_install_journal_t recovered;
    if (result == COMPANION_U5_COTA_INSTALL_LOAD_PENDING) {
        return true;
    }
    if (owner->trial_resume_only &&
        (result != COMPANION_U5_COTA_INSTALL_LOAD_VALID || !owner->recovery.selected.finished ||
         !owner->recovery.selected.erase_ready)) {
        owner->state = COMPANION_U5_COTA_INSTALL_FAULT;
        return false;
    }
    if (result == COMPANION_U5_COTA_INSTALL_LOAD_EMPTY) {
        owner->state = owner->start_requested ? COMPANION_U5_COTA_INSTALL_BEGIN_PENDING
                                              : COMPANION_U5_COTA_INSTALL_IDLE;
        return true;
    }
    recovered = owner->recovery.selected;
    if (result != COMPANION_U5_COTA_INSTALL_LOAD_VALID ||
        !exact_admission(owner, recovered.transaction, &recovered.identity)) {
        owner->state = COMPANION_U5_COTA_INSTALL_FAULT;
        return false;
    }
    owner->journal = recovered;
    if (!recovered.erase_ready) {
        if (!companion_u5_ota_staging_begin_deferred(
                &owner->staging, &owner->guarded_staging_backend, recovered.identity.image_bytes)) {
            owner->state = COMPANION_U5_COTA_INSTALL_FAULT;
            return false;
        }
        owner->state = COMPANION_U5_COTA_INSTALL_PREPARING;
    } else if (recovered.trial_pending || recovered.trial_armed) {
        const companion_u5_cota_trial_boot_state_t trial_state =
            owner->config.trial_boot_state(owner->config.context, &recovered.identity);

        /* Once trial intent exists, MCUboot may have replaced Secondary with
         * the prior
         * image. Only a measured Primary can prove this boot. */
        if (trial_state == COMPANION_U5_COTA_TRIAL_BOOT_CANDIDATE_RUNNING ||
            trial_state == COMPANION_U5_COTA_TRIAL_BOOT_PENDING_RESET) {
            if (owner->candidate_boot_recorded &&
                (trial_state != COMPANION_U5_COTA_TRIAL_BOOT_CANDIDATE_RUNNING ||
                 recovered.transaction != owner->recorded_transaction ||
                 recovered.trial_attempts != owner->recorded_trial_attempts ||
                 memcmp(recovered.identity.image_sha256, owner->recorded_image_sha256,
                        sizeof(owner->recorded_image_sha256)) != 0)) {
                owner->state = COMPANION_U5_COTA_INSTALL_FAULT;
                return false;
            }
            if (trial_state == COMPANION_U5_COTA_TRIAL_BOOT_CANDIDATE_RUNNING &&
                !owner->candidate_boot_recorded && recovered.trial_attempts >= 3U) {
                owner->state = COMPANION_U5_COTA_INSTALL_FAULT;
                return false;
            }
            owner->candidate_boot_pending =
                trial_state == COMPANION_U5_COTA_TRIAL_BOOT_CANDIDATE_RUNNING &&
                !owner->candidate_boot_recorded;
            owner->state = COMPANION_U5_COTA_INSTALL_TRIAL_ARMED;
        } else {
            owner->state = COMPANION_U5_COTA_INSTALL_FAULT;
            return false;
        }
    } else if (!companion_u5_ota_staging_resume(&owner->staging, &owner->guarded_staging_backend,
                                                recovered.identity.image_bytes,
                                                recovered.committed_bytes)) {
        owner->state = COMPANION_U5_COTA_INSTALL_FAULT;
        return false;
    } else if (recovered.finished) {
        if (tc_sha256_init(&owner->hash) != TC_CRYPTO_SUCCESS) {
            owner->state = COMPANION_U5_COTA_INSTALL_FAULT;
            return false;
        }
        owner->hash_offset = 0U;
        owner->hash_initialized = true;
        owner->state = COMPANION_U5_COTA_INSTALL_CHECKING;
    } else {
        owner->state = COMPANION_U5_COTA_INSTALL_READY;
    }
    return true;
}

bool companion_u5_cota_install_owner_init(companion_u5_cota_install_owner_t *owner,
                                          const companion_u5_cota_install_owner_config_t *config) {
    if (owner == NULL || config == NULL || config->journal_storage.read == NULL ||
        config->journal_storage.erase_page == NULL || config->journal_storage.program == NULL ||
        config->journal_storage.read_image == NULL || config->staging_backend.erase == NULL ||
        config->staging_backend.write == NULL || config->staging_backend.read == NULL ||
        config->stable_power == NULL || config->safety_ok == NULL ||
        config->validate_boot_image == NULL || config->arm_trial == NULL ||
        config->trial_boot_state == NULL || config->request_reset == NULL) {
        return false;
    }
    memset(owner, 0, sizeof(*owner));
    owner->config = *config;
    owner->guarded_journal_storage = (companion_u5_cota_install_storage_t){
        .context = owner,
        .read = guarded_journal_read,
        .erase_page = guarded_journal_erase,
        .program = guarded_journal_program,
        .read_image = guarded_image_read,
    };
    owner->guarded_staging_backend = (companion_u5_ota_staging_backend_t){
        .context = owner,
        .erase = guarded_staging_erase,
        .write = guarded_staging_write,
        .read = guarded_staging_read,
    };
    owner->initialized = true;
    owner->state = COMPANION_U5_COTA_INSTALL_IDLE;
    return true;
}

bool companion_u5_cota_install_owner_bind_admission(
    companion_u5_cota_install_owner_t *owner, uint32_t transaction,
    const companion_u5_cota_image_identity_t *identity) {
    if (owner == NULL || !owner->initialized || transaction == 0U || identity == NULL ||
        identity->image_bytes == 0U || identity->security_counter == 0U) {
        return false;
    }
    if (owner->admission_bound &&
        (owner->admitted_transaction != transaction ||
         !companion_u5_cota_image_identity_equal(&owner->admitted_identity, identity))) {
        return false;
    }
    if (owner->admission_bound) {
        return owner->state != COMPANION_U5_COTA_INSTALL_FAULT;
    }
    owner->admitted_transaction = transaction;
    owner->admitted_identity = *identity;
    owner->admission_bound = true;
    owner->trial_resume_only = false;
    owner->start_requested = false;
    owner->state = COMPANION_U5_COTA_INSTALL_RECOVERING;
    return companion_u5_cota_install_recovery_start(&owner->guarded_journal_storage,
                                                    &owner->recovery);
}

bool companion_u5_cota_install_owner_bind_trial_admission(
    companion_u5_cota_install_owner_t *owner, uint32_t transaction,
    const companion_u5_cota_image_identity_t *identity) {
    if (owner == NULL || owner->admission_bound ||
        !companion_u5_cota_install_owner_bind_admission(owner, transaction, identity)) {
        return false;
    }
    owner->trial_resume_only = true;
    return true;
}

bool companion_u5_cota_install_owner_record_measured_candidate_boot(
    companion_u5_cota_install_owner_t *owner, companion_u5_cota_install_recovery_t *recovery,
    uint32_t transaction, const companion_u5_cota_image_identity_t *measured_identity) {
    companion_u5_cota_install_journal_t updated;
    if (owner == NULL || !owner->initialized || owner->admission_bound ||
        owner->state != COMPANION_U5_COTA_INSTALL_IDLE || owner->candidate_boot_recorded ||
        recovery == NULL || recovery->storage != &owner->config.journal_storage ||
        recovery->result != COMPANION_U5_COTA_INSTALL_LOAD_VALID || transaction == 0U ||
        measured_identity == NULL || !recovery->selected.initialized ||
        recovery->selected.transaction != transaction || !recovery->selected.finished ||
        !recovery->selected.trial_pending || recovery->selected.trial_attempts >= 3U ||
        !companion_u5_cota_image_identity_equal(&recovery->selected.identity, measured_identity) ||
        !facts_ready(owner)) {
        return false;
    }
    updated = recovery->selected;
    if (!companion_u5_cota_install_journal_record_candidate_boot(&owner->guarded_journal_storage,
                                                                 &updated)) {
        return false;
    }
    recovery->selected = updated;
    owner->candidate_boot_recorded = true;
    owner->recorded_transaction = transaction;
    owner->recorded_trial_attempts = updated.trial_attempts;
    memcpy(owner->recorded_image_sha256, updated.identity.image_sha256,
           sizeof(owner->recorded_image_sha256));
    return true;
}

void companion_u5_cota_install_owner_suspend(companion_u5_cota_install_owner_t *owner) {
    if (owner == NULL || !owner->initialized) {
        return;
    }
    owner->admission_bound = false;
    owner->trial_resume_only = false;
    owner->resume_peer_transaction = 0U;
    owner->resume_peer_received_ms = 0U;
    owner->start_requested = false;
    owner->hash_initialized = false;
    owner->candidate_boot_pending = false;
    owner->state = COMPANION_U5_COTA_INSTALL_IDLE;
    memset(&owner->journal, 0, sizeof(owner->journal));
    memset(&owner->recovery, 0, sizeof(owner->recovery));
    memset(&owner->staging, 0, sizeof(owner->staging));
}

static bool begin_response(const companion_u5_cota_install_owner_t *owner, uint8_t action,
                           uint8_t *response) {
    uint8_t state;
    if (owner->state == COMPANION_U5_COTA_INSTALL_RECOVERING ||
        owner->state == COMPANION_U5_COTA_INSTALL_BEGIN_PENDING) {
        return companion_u5_cota_image_response_encode(
            "CBR1", action, 1U, 0U, owner->admitted_identity.image_bytes, 0U,
            owner->admitted_identity.image_sha256, response);
    }
    if (owner->state == COMPANION_U5_COTA_INSTALL_PREPARING) {
        state = 1U;
    } else if (owner->state == COMPANION_U5_COTA_INSTALL_READY) {
        state = 2U;
    } else if (owner->state == COMPANION_U5_COTA_INSTALL_FINISHED ||
               owner->state == COMPANION_U5_COTA_INSTALL_TRIAL_PENDING ||
               owner->state == COMPANION_U5_COTA_INSTALL_TRIAL_ARMED) {
        state = 3U;
    } else {
        return false;
    }
    return companion_u5_cota_image_response_encode(
        "CBR1", action, state, 0U, owner->journal.identity.image_bytes,
        owner->journal.committed_bytes, owner->journal.identity.image_sha256, response);
}

static bool finish_response(const companion_u5_cota_install_owner_t *owner, uint8_t action,
                            uint8_t *response) {
    uint8_t state;
    if (owner->state == COMPANION_U5_COTA_INSTALL_CHECKING) {
        state = 1U;
    } else if (owner->state == COMPANION_U5_COTA_INSTALL_FINISHED ||
               owner->state == COMPANION_U5_COTA_INSTALL_TRIAL_PENDING ||
               owner->state == COMPANION_U5_COTA_INSTALL_TRIAL_ARMED) {
        state = 2U;
    } else {
        return false;
    }
    return companion_u5_cota_image_response_encode(
        "CFR1", action, state, 0U, owner->journal.identity.image_bytes,
        owner->journal.committed_bytes, owner->journal.identity.image_sha256, response);
}

static bool handle_begin(companion_u5_cota_install_owner_t *owner, uint32_t transaction,
                         const uint8_t *payload, size_t payload_length, uint8_t *response,
                         size_t *response_length, uint8_t *response_flags) {
    companion_u5_cota_image_request_t request;
    if (!companion_u5_cota_image_request_decode(payload, payload_length, "CIB1", &request)) {
        set_error(COMPANION_U5_COTA_IMAGE_ERROR_MALFORMED, response, response_length,
                  response_flags);
        return true;
    }
    if (!exact_admission(owner, transaction, &request.identity)) {
        set_error(COMPANION_U5_COTA_IMAGE_ERROR_BINDING, response, response_length, response_flags);
        return true;
    }
    if (request.action == COMPANION_U5_COTA_IMAGE_ACTION_START &&
        (owner->state == COMPANION_U5_COTA_INSTALL_IDLE ||
         owner->state == COMPANION_U5_COTA_INSTALL_RECOVERING)) {
        if (!facts_ready(owner)) {
            set_error(owner->config.stable_power(owner->config.context)
                          ? COMPANION_U5_COTA_IMAGE_ERROR_SAFETY
                          : COMPANION_U5_COTA_IMAGE_ERROR_POWER,
                      response, response_length, response_flags);
            return true;
        }
        owner->start_requested = true;
        if (owner->state == COMPANION_U5_COTA_INSTALL_IDLE) {
            owner->state = COMPANION_U5_COTA_INSTALL_BEGIN_PENDING;
        }
    }
    if (!begin_response(owner, (uint8_t)request.action, response)) {
        set_error(COMPANION_U5_COTA_IMAGE_ERROR_STATE, response, response_length, response_flags);
    } else {
        *response_length = COMPANION_U5_COTA_IMAGE_RESPONSE_BYTES;
        *response_flags = 1U;
    }
    return true;
}

static bool exact_duplicate(const companion_u5_cota_install_owner_t *owner,
                            const companion_u5_cota_image_write_t *write) {
    uint8_t stored[COMPANION_U5_COTA_IMAGE_WRITE_MAX_BYTES];
    return write->offset < owner->journal.committed_bytes &&
           write->data_bytes <= owner->journal.committed_bytes - write->offset &&
           owner->config.journal_storage.read_image(owner->config.journal_storage.context,
                                                    write->offset, stored, write->data_bytes) &&
           memcmp(stored, write->data, write->data_bytes) == 0;
}

static bool handle_write(companion_u5_cota_install_owner_t *owner, uint32_t transaction,
                         const uint8_t *payload, size_t payload_length, uint8_t *response,
                         size_t *response_length, uint8_t *response_flags) {
    companion_u5_cota_image_write_t write;
    uint8_t flags = 0U;
    if (!companion_u5_cota_image_write_decode(payload, payload_length, &write)) {
        set_error(COMPANION_U5_COTA_IMAGE_ERROR_MALFORMED, response, response_length,
                  response_flags);
        return true;
    }
    if (!exact_transaction(owner, transaction)) {
        set_error(COMPANION_U5_COTA_IMAGE_ERROR_BINDING, response, response_length, response_flags);
        return true;
    }
    if (owner->state != COMPANION_U5_COTA_INSTALL_READY ||
        write.image_bytes != owner->journal.identity.image_bytes) {
        set_error(COMPANION_U5_COTA_IMAGE_ERROR_STATE, response, response_length, response_flags);
        return true;
    }
    if (!facts_ready(owner)) {
        set_error(owner->config.stable_power(owner->config.context)
                      ? COMPANION_U5_COTA_IMAGE_ERROR_SAFETY
                      : COMPANION_U5_COTA_IMAGE_ERROR_POWER,
                  response, response_length, response_flags);
        return true;
    }
    if (exact_duplicate(owner, &write)) {
        flags = 1U;
    } else if (write.offset == owner->journal.committed_bytes) {
        const uint32_t next = write.offset + write.data_bytes;
        const uint32_t data_crc = companion_u5_cota_install_crc32(write.data, write.data_bytes);
        if (!companion_u5_ota_staging_write(&owner->staging, write.offset, write.data,
                                            write.data_bytes) ||
            !companion_u5_cota_install_journal_commit_progress(&owner->guarded_journal_storage,
                                                               &owner->journal, next, data_crc)) {
            owner->state = COMPANION_U5_COTA_INSTALL_FAULT;
            set_error(COMPANION_U5_COTA_IMAGE_ERROR_DURABILITY, response, response_length,
                      response_flags);
            return true;
        }
    } else {
        set_error(COMPANION_U5_COTA_IMAGE_ERROR_RANGE, response, response_length, response_flags);
        return true;
    }
    /* A duplicate still performs a Flash read. A late authority loss must not
     * turn that
     * read, or the final journal readback, into a successful ACK. */
    if (!effect_allowed(owner)) {
        set_fact_error(owner, response, response_length, response_flags);
        return true;
    }
    if (!companion_u5_cota_image_write_response_encode(
            2U, flags, owner->journal.identity.image_bytes, owner->journal.committed_bytes,
            owner->journal.identity.image_sha256, response)) {
        return false;
    }
    *response_length = COMPANION_U5_COTA_IMAGE_RESPONSE_BYTES;
    *response_flags = 1U;
    return true;
}

static bool handle_finish(companion_u5_cota_install_owner_t *owner, uint32_t transaction,
                          const uint8_t *payload, size_t payload_length, uint8_t *response,
                          size_t *response_length, uint8_t *response_flags) {
    companion_u5_cota_image_request_t request;
    if (!companion_u5_cota_image_request_decode(payload, payload_length, "CIF1", &request)) {
        set_error(COMPANION_U5_COTA_IMAGE_ERROR_MALFORMED, response, response_length,
                  response_flags);
        return true;
    }
    if (!exact_admission(owner, transaction, &request.identity)) {
        set_error(COMPANION_U5_COTA_IMAGE_ERROR_BINDING, response, response_length, response_flags);
        return true;
    }
    if (request.action == COMPANION_U5_COTA_IMAGE_ACTION_START &&
        owner->state == COMPANION_U5_COTA_INSTALL_READY &&
        owner->journal.committed_bytes == owner->journal.identity.image_bytes) {
        if (!facts_ready(owner)) {
            set_fact_error(owner, response, response_length, response_flags);
            return true;
        }
        if (tc_sha256_init(&owner->hash) != TC_CRYPTO_SUCCESS) {
            set_error(COMPANION_U5_COTA_IMAGE_ERROR_VERIFY, response, response_length,
                      response_flags);
            return true;
        }
        owner->hash_offset = 0U;
        owner->hash_initialized = true;
        owner->state = COMPANION_U5_COTA_INSTALL_CHECKING;
    }
    if (!finish_response(owner, (uint8_t)request.action, response)) {
        set_error(COMPANION_U5_COTA_IMAGE_ERROR_STATE, response, response_length, response_flags);
    } else {
        *response_length = COMPANION_U5_COTA_IMAGE_RESPONSE_BYTES;
        *response_flags = 1U;
    }
    return true;
}

static bool handle_trial(companion_u5_cota_install_owner_t *owner, uint32_t transaction,
                         const uint8_t *payload, size_t payload_length, uint8_t *response,
                         size_t *response_length, uint8_t *response_flags) {
    companion_u5_cota_image_identity_t identity;
    if (!companion_u5_cota_image_trial_decode(payload, payload_length, &identity)) {
        set_error(COMPANION_U5_COTA_IMAGE_ERROR_MALFORMED, response, response_length,
                  response_flags);
        return true;
    }
    if (!exact_admission(owner, transaction, &identity)) {
        set_error(COMPANION_U5_COTA_IMAGE_ERROR_BINDING, response, response_length, response_flags);
        return true;
    }
    if (owner->state != COMPANION_U5_COTA_INSTALL_FINISHED &&
        owner->state != COMPANION_U5_COTA_INSTALL_TRIAL_PENDING &&
        owner->state != COMPANION_U5_COTA_INSTALL_TRIAL_ARMED) {
        set_error(COMPANION_U5_COTA_IMAGE_ERROR_STATE, response, response_length, response_flags);
        return true;
    }
    if (owner->state != COMPANION_U5_COTA_INSTALL_TRIAL_ARMED && !facts_ready(owner)) {
        set_error(owner->config.stable_power(owner->config.context)
                      ? COMPANION_U5_COTA_IMAGE_ERROR_SAFETY
                      : COMPANION_U5_COTA_IMAGE_ERROR_POWER,
                  response, response_length, response_flags);
        return true;
    }
    if (owner->state == COMPANION_U5_COTA_INSTALL_TRIAL_ARMED) {
        goto encode_response;
    }
    if (owner->state == COMPANION_U5_COTA_INSTALL_FINISHED) {
        if (!companion_u5_cota_install_journal_append(
                &owner->guarded_journal_storage, &owner->journal,
                COMPANION_U5_COTA_INSTALL_RECORD_TRIAL_PENDING, identity.image_bytes, 0U)) {
            owner->state = COMPANION_U5_COTA_INSTALL_FAULT;
            set_error(COMPANION_U5_COTA_IMAGE_ERROR_DURABILITY, response, response_length,
                      response_flags);
            return true;
        }
        owner->state = COMPANION_U5_COTA_INSTALL_TRIAL_PENDING;
    }
    /* Persisting intent and arming may take enough time for power/safety to
     * change. Each
     * following write requires a new local observation. */
    if (!facts_ready(owner)) {
        set_fact_error(owner, response, response_length, response_flags);
        return true;
    }
    if (!owner->config.arm_trial(owner->config.context, &identity)) {
        owner->state = COMPANION_U5_COTA_INSTALL_FAULT;
        set_error(COMPANION_U5_COTA_IMAGE_ERROR_BOOT_IMAGE, response, response_length,
                  response_flags);
        return true;
    }
    if (!facts_ready(owner)) {
        /* Trial is already armed but its durable acknowledgement is absent.
         * Preserve
         * that fact and require recovery rather than retrying it. */
        owner->state = COMPANION_U5_COTA_INSTALL_FAULT;
        set_error(COMPANION_U5_COTA_IMAGE_ERROR_DURABILITY, response, response_length,
                  response_flags);
        return true;
    }
    if (!companion_u5_cota_install_journal_append(&owner->guarded_journal_storage, &owner->journal,
                                                  COMPANION_U5_COTA_INSTALL_RECORD_TRIAL_ARMED,
                                                  identity.image_bytes, 0U)) {
        owner->state = COMPANION_U5_COTA_INSTALL_FAULT;
        set_error(COMPANION_U5_COTA_IMAGE_ERROR_BOOT_IMAGE, response, response_length,
                  response_flags);
        return true;
    }
    if (!effect_allowed(owner)) {
        set_fact_error(owner, response, response_length, response_flags);
        return true;
    }
    owner->state = COMPANION_U5_COTA_INSTALL_TRIAL_ARMED;
encode_response:
    if (!companion_u5_cota_image_trial_response_encode(identity.image_bytes, identity.image_sha256,
                                                       response)) {
        return false;
    }
    *response_length = COMPANION_U5_COTA_IMAGE_RESPONSE_BYTES;
    *response_flags = 1U;
    return true;
}

bool companion_u5_cota_install_owner_handle(companion_u5_cota_install_owner_t *owner,
                                            uint8_t operation, uint32_t transaction,
                                            const uint8_t *payload, size_t payload_length,
                                            uint8_t *response, size_t response_capacity,
                                            size_t *response_length, uint8_t *response_flags) {
    if (owner == NULL || !owner->initialized || payload == NULL || response == NULL ||
        response_length == NULL || response_flags == NULL ||
        response_capacity < COMPANION_U5_COTA_IMAGE_RESPONSE_BYTES || transaction == 0U) {
        return false;
    }
    *response_length = 0U;
    *response_flags = 0U;
    switch (operation) {
    case COTA_OPERATION_IMAGE_BEGIN:
        return handle_begin(owner, transaction, payload, payload_length, response, response_length,
                            response_flags);
    case COTA_OPERATION_IMAGE_WRITE:
        return handle_write(owner, transaction, payload, payload_length, response, response_length,
                            response_flags);
    case COTA_OPERATION_IMAGE_FINISH:
        return handle_finish(owner, transaction, payload, payload_length, response, response_length,
                             response_flags);
    case COTA_OPERATION_TRIAL:
        return handle_trial(owner, transaction, payload, payload_length, response, response_length,
                            response_flags);
    default:
        return false;
    }
}

bool companion_u5_cota_install_owner_poll(companion_u5_cota_install_owner_t *owner) {
    if (owner == NULL || !owner->initialized || owner->state == COMPANION_U5_COTA_INSTALL_FAULT) {
        return false;
    }
    if (!owner->admission_bound) {
        return true;
    }
    if (owner->state == COMPANION_U5_COTA_INSTALL_RECOVERING) {
        return recover_existing(owner);
    }
    if (owner->state == COMPANION_U5_COTA_INSTALL_TRIAL_ARMED && owner->candidate_boot_pending) {
        if (!facts_ready(owner)) {
            return true;
        }
        if (owner->config.trial_boot_state(owner->config.context, &owner->journal.identity) !=
                COMPANION_U5_COTA_TRIAL_BOOT_CANDIDATE_RUNNING ||
            !companion_u5_cota_install_journal_record_candidate_boot(
                &owner->guarded_journal_storage, &owner->journal)) {
            owner->state = COMPANION_U5_COTA_INSTALL_FAULT;
            return false;
        }
        owner->candidate_boot_pending = false;
        owner->candidate_boot_recorded = true;
        owner->recorded_transaction = owner->journal.transaction;
        owner->recorded_trial_attempts = owner->journal.trial_attempts;
        memcpy(owner->recorded_image_sha256, owner->journal.identity.image_sha256,
               sizeof(owner->recorded_image_sha256));
        return true;
    }
    if (owner->state == COMPANION_U5_COTA_INSTALL_BEGIN_PENDING) {
        if (!facts_ready(owner)) {
            return true;
        }
        if (!companion_u5_cota_install_journal_begin_recovered(
                &owner->recovery, owner->admitted_transaction, &owner->admitted_identity,
                &owner->journal) ||
            !companion_u5_ota_staging_begin_deferred(&owner->staging,
                                                     &owner->guarded_staging_backend,
                                                     owner->admitted_identity.image_bytes)) {
            owner->state = COMPANION_U5_COTA_INSTALL_FAULT;
            return false;
        }
        owner->state = COMPANION_U5_COTA_INSTALL_PREPARING;
        return true;
    }
    if (owner->state == COMPANION_U5_COTA_INSTALL_PREPARING) {
        if (!facts_ready(owner)) {
            return true;
        }
        if (!owner->staging.ready && !companion_u5_ota_staging_prepare_step(&owner->staging)) {
            owner->state = COMPANION_U5_COTA_INSTALL_FAULT;
            return false;
        }
        if (owner->staging.ready && !facts_ready(owner)) {
            return true;
        }
        if (owner->staging.ready && !companion_u5_cota_install_journal_append(
                                        &owner->guarded_journal_storage, &owner->journal,
                                        COMPANION_U5_COTA_INSTALL_RECORD_ERASE_READY, 0U, 0U)) {
            owner->state = COMPANION_U5_COTA_INSTALL_FAULT;
            return false;
        }
        if (owner->staging.ready) {
            owner->state = COMPANION_U5_COTA_INSTALL_READY;
        }
        return true;
    }
    if (owner->state != COMPANION_U5_COTA_INSTALL_CHECKING) {
        return true;
    }
    if (owner->hash_initialized) {
        size_t count;
        count = owner->journal.identity.image_bytes - owner->hash_offset;
        if (count > sizeof(owner->hash_buffer)) {
            count = sizeof(owner->hash_buffer);
        }
        if (count != 0U &&
            (!owner->config.journal_storage.read_image(owner->config.journal_storage.context,
                                                       owner->hash_offset, owner->hash_buffer,
                                                       count) ||
             tc_sha256_update(&owner->hash, owner->hash_buffer, count) != TC_CRYPTO_SUCCESS)) {
            owner->state = COMPANION_U5_COTA_INSTALL_FAULT;
            return false;
        }
        owner->hash_offset += (uint32_t)count;
        if (owner->hash_offset != owner->journal.identity.image_bytes) {
            return true;
        }
        if (tc_sha256_final(owner->hash_digest, &owner->hash) != TC_CRYPTO_SUCCESS ||
            memcmp(owner->hash_digest, owner->journal.identity.image_sha256, 32U) != 0 ||
            !owner->config.validate_boot_image(owner->config.context, &owner->journal.identity)) {
            owner->state = COMPANION_U5_COTA_INSTALL_FAULT;
            return false;
        }
        owner->hash_initialized = false;
    }
    if (!facts_ready(owner)) {
        return true;
    }
    if (!owner->journal.finished &&
        !companion_u5_cota_install_journal_append(&owner->guarded_journal_storage, &owner->journal,
                                                  COMPANION_U5_COTA_INSTALL_RECORD_FINISHED,
                                                  owner->journal.identity.image_bytes, 0U)) {
        owner->state = COMPANION_U5_COTA_INSTALL_FAULT;
        return false;
    }
    owner->state = owner->journal.trial_armed
                       ? COMPANION_U5_COTA_INSTALL_TRIAL_ARMED
                       : (owner->journal.trial_pending ? COMPANION_U5_COTA_INSTALL_TRIAL_PENDING
                                                       : COMPANION_U5_COTA_INSTALL_FINISHED);
    return true;
}
