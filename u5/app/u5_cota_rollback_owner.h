#ifndef COMPANION_U5_COTA_ROLLBACK_OWNER_H
#define COMPANION_U5_COTA_ROLLBACK_OWNER_H

#include "u5_cota_decision_authorizer.h"
#include "u5_cota_install_journal.h"

enum {
    COMPANION_U5_COTA_ROLLBACK_RESET_PENDING = 1U,
    COMPANION_U5_COTA_ROLLBACK_SOURCE_RUNNING = 2U,
    COMPANION_U5_COTA_ROLLBACK_SEAL_BYTES = 352U,
};

/* Zero means the actual boot predicates hold. BUSY means bounded measurement
 * is incomplete. advance permits one measurement slice, never an image write.
 * With advance=false this must only recheck current boot metadata and the
 * already verified immutable old slot; no full-image validation in reset. */
typedef companion_u5_cota_image_error_t (*companion_u5_cota_rollback_boot_read_fn)(
    void *context, const uint8_t body[U5_COTA_ADMIT_BODY_BYTES], bool source_running, bool advance);

typedef struct {
    companion_u5_cota_admission_storage_t admission_storage;
    companion_u5_cota_install_storage_t install_storage;
    companion_u5_cota_decision_evidence_read_fn read_evidence;
    void *evidence_context;
    companion_u5_cota_rollback_boot_read_fn read_boot;
    void *boot_context;
} companion_u5_cota_rollback_owner_config_t;

typedef struct {
    companion_u5_cota_rollback_owner_config_t config;
    companion_u5_cota_install_recovery_t recovery;
    companion_u5_cota_image_identity_t identity;
    uint8_t body[U5_COTA_ADMIT_BODY_BYTES];
    uint8_t trial_seal[COMPANION_U5_COTA_ROLLBACK_SEAL_BYTES];
    uint32_t transaction;
    bool initialized, active, source_running, sealed;
} companion_u5_cota_rollback_owner_t;

bool companion_u5_cota_rollback_owner_init(companion_u5_cota_rollback_owner_t *owner,
                                           const companion_u5_cota_rollback_owner_config_t *config);
void companion_u5_cota_rollback_owner_invalidate(companion_u5_cota_rollback_owner_t *owner);
/* Exactly one read-only journal or old-image measurement slice per poll. */
void companion_u5_cota_rollback_owner_poll(companion_u5_cota_rollback_owner_t *owner);
/* Rechecks admission/decision/floor, original peer freshness, power/safety,
 * independent binding and actual boot state on EVERY call, including reset. */
companion_u5_cota_image_error_t
companion_u5_cota_rollback_owner_prepare(void *context, uint32_t transaction, uint32_t now_ms,
                                         const companion_u5_cota_image_identity_t *identity,
                                         uint8_t *state);

#endif
