#ifndef COMPANION_S3_COTA_CANDIDATE_BOOT_NVS_H
#define COMPANION_S3_COTA_CANDIDATE_BOOT_NVS_H

#include "nvs.h"
#include "s3_cota_candidate_boot_journal.h"

typedef struct {
    companion_s3_cota_candidate_boot_journal_t journal;
    bool (*write_allowed)(void *context);
    void *context;
    nvs_handle_t handle;
    uint8_t pending_slot;
    bool initialized;
    bool has_handle;
    bool writable;
    bool pending;
} companion_s3_cota_candidate_boot_nvs_t;

/* NVS must already be initialized. Open never creates or repairs a namespace;
 * record may create it only for an exactly measured, admitted candidate. */
bool companion_s3_cota_candidate_boot_nvs_open(companion_s3_cota_candidate_boot_nvs_t *target);
bool companion_s3_cota_candidate_boot_nvs_open_guarded(
    companion_s3_cota_candidate_boot_nvs_t *target, bool (*write_allowed)(void *), void *context);
void companion_s3_cota_candidate_boot_nvs_close(companion_s3_cota_candidate_boot_nvs_t *target);
bool companion_s3_cota_candidate_boot_nvs_record(
    companion_s3_cota_candidate_boot_nvs_t *target,
    const companion_s3_cota_candidate_boot_identity_t *identity, uint8_t *attempts);

#endif
