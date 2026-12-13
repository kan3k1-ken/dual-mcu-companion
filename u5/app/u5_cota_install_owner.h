#ifndef COMPANION_U5_COTA_INSTALL_OWNER_H
#define COMPANION_U5_COTA_INSTALL_OWNER_H

#include "u5_cota_image_transfer.h"
#include "u5_cota_install_journal.h"
#include "u5_ota_staging.h"

#include <tinycrypt/constants.h>
#include <tinycrypt/sha256.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    COMPANION_U5_COTA_INSTALL_IDLE = 0,
    COMPANION_U5_COTA_INSTALL_PREPARING,
    COMPANION_U5_COTA_INSTALL_READY,
    COMPANION_U5_COTA_INSTALL_CHECKING,
    COMPANION_U5_COTA_INSTALL_FINISHED,
    COMPANION_U5_COTA_INSTALL_TRIAL_PENDING,
    COMPANION_U5_COTA_INSTALL_TRIAL_ARMED,
    COMPANION_U5_COTA_INSTALL_FAULT,
    COMPANION_U5_COTA_INSTALL_RECOVERING,
    COMPANION_U5_COTA_INSTALL_BEGIN_PENDING,
} companion_u5_cota_install_state_t;

typedef bool (*companion_u5_cota_install_fact_fn)(void *context);
typedef bool (*companion_u5_cota_install_validate_fn)(
    void *context, const companion_u5_cota_image_identity_t *identity);
typedef bool (*companion_u5_cota_install_arm_trial_fn)(
    void *context, const companion_u5_cota_image_identity_t *identity);
typedef void (*companion_u5_cota_install_reset_fn)(void *context);
struct companion_u5_cota_snapshot;
typedef bool (*companion_u5_cota_install_resume_fn)(void *context, uint32_t transaction,
                                                    const struct companion_u5_cota_snapshot *peer,
                                                    companion_u5_cota_image_identity_t *identity);

/* A recovered trial cannot be inferred from Secondary: MCUboot may have
 * swapped its bytes out. Target facts must account for the current Primary. */
typedef enum {
    COMPANION_U5_COTA_TRIAL_BOOT_INVALID = 0,
    COMPANION_U5_COTA_TRIAL_BOOT_CANDIDATE_RUNNING,
    COMPANION_U5_COTA_TRIAL_BOOT_PENDING_RESET,
    COMPANION_U5_COTA_TRIAL_BOOT_ROLLED_BACK,
} companion_u5_cota_trial_boot_state_t;

typedef companion_u5_cota_trial_boot_state_t (*companion_u5_cota_install_trial_boot_state_fn)(
    void *context, const companion_u5_cota_image_identity_t *identity);

typedef struct {
    companion_u5_cota_install_storage_t journal_storage;
    companion_u5_ota_staging_backend_t staging_backend;
    companion_u5_cota_install_fact_fn stable_power;
    companion_u5_cota_install_fact_fn safety_ok;
    companion_u5_cota_install_validate_fn validate_boot_image;
    companion_u5_cota_install_arm_trial_fn arm_trial;
    companion_u5_cota_install_trial_boot_state_fn trial_boot_state;
    companion_u5_cota_install_reset_fn request_reset;
    /* Cheap final boot-metadata recheck; no full Primary hash at UART drain. */
    companion_u5_cota_install_fact_fn trial_reset_ready;
    companion_u5_cota_install_fact_fn confirmed_reset_ready;
    companion_u5_cota_install_resume_fn resume_admission;
    companion_u5_cota_install_resume_fn resume_trial_admission;
    void *resume_context;
    void *context;
} companion_u5_cota_install_owner_config_t;

typedef struct {
    companion_u5_cota_install_owner_config_t config;
    /* Installer-local guards retain raw callback contexts in config. Other
     * owners keep their separate recovery authority. Do not move after init. */
    companion_u5_cota_install_storage_t guarded_journal_storage;
    companion_u5_ota_staging_backend_t guarded_staging_backend;
    companion_u5_cota_install_journal_t journal;
    companion_u5_cota_install_recovery_t recovery;
    companion_u5_ota_staging_t staging;
    companion_u5_cota_image_identity_t admitted_identity;
    uint32_t admitted_transaction;
    uint32_t hash_offset;
    uint8_t hash_buffer[COMPANION_U5_COTA_IMAGE_WRITE_MAX_BYTES];
    uint8_t hash_digest[32];
    uint8_t recorded_image_sha256[32];
    uint32_t recorded_transaction;
    /* Read-only source SNAPSHOT proof. Cleared on transport loss, never used
     * to authorize a write or select an image. */
    uint32_t resume_peer_transaction, resume_peer_received_ms;
    uint8_t recorded_trial_attempts;
    bool initialized;
    bool admission_bound;
    bool trial_resume_only;
    bool hash_initialized;
    bool start_requested;
    bool candidate_boot_pending;
    bool candidate_boot_recorded;
    companion_u5_cota_install_state_t state;
    struct tc_sha256_state_struct hash;
} companion_u5_cota_install_owner_t;

bool companion_u5_cota_install_owner_init(companion_u5_cota_install_owner_t *owner,
                                          const companion_u5_cota_install_owner_config_t *config);
/* Called only after the existing ADMIT owner has verified and durably published
 * its matching CJD1 body. This copies no request bytes into authorization. */
bool companion_u5_cota_install_owner_bind_admission(
    companion_u5_cota_install_owner_t *owner, uint32_t transaction,
    const companion_u5_cota_image_identity_t *identity);
/* Recover only a completed installation. Empty or partial transfer journals
 * fail before staging can erase or program any image bytes. */
bool companion_u5_cota_install_owner_bind_trial_admission(
    companion_u5_cota_install_owner_t *owner, uint32_t transaction,
    const companion_u5_cota_image_identity_t *identity);
/* Startup-only path. The caller must independently measure an unconfirmed
 * Primary and reconcile CJD1 before supplying its exact recovered identity.
 * This records one boot without admitting IMAGE requests. */
bool companion_u5_cota_install_owner_record_measured_candidate_boot(
    companion_u5_cota_install_owner_t *owner, companion_u5_cota_install_recovery_t *recovery,
    uint32_t transaction, const companion_u5_cota_image_identity_t *measured_identity);
/* Cancels volatile work only; recovery must be restarted after fresh admission. */
void companion_u5_cota_install_owner_suspend(companion_u5_cota_install_owner_t *owner);
/* Performs one recovery step, one Flash page erase, or one hash slice.
 * Final MCUboot validation timing remains a separate target bound. */
bool companion_u5_cota_install_owner_poll(companion_u5_cota_install_owner_t *owner);
/* Handles one already session-validated business request. response_flags is
 * exactly 1 for success or 3 for a two-byte COTA error payload. */
bool companion_u5_cota_install_owner_handle(companion_u5_cota_install_owner_t *owner,
                                            uint8_t operation, uint32_t transaction,
                                            const uint8_t *payload, size_t payload_length,
                                            uint8_t *response, size_t response_capacity,
                                            size_t *response_length, uint8_t *response_flags);

#endif
