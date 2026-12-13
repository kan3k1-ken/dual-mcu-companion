#ifndef COMPANION_S3_COTA_DECISION_NVS_H
#define COMPANION_S3_COTA_DECISION_NVS_H

#include "nvs.h"
#include "s3_cota_decision_journal.h"

typedef bool (*companion_s3_cota_decision_authorize_fn)(
    void *context, const uint8_t body[COMPANION_S3_COTA_DECISION_BODY_BYTES],
    const companion_s3_cota_decision_snapshot_t *current);
typedef bool (*companion_s3_cota_decision_write_allowed_fn)(void *context);

typedef struct {
    companion_s3_cota_decision_journal_t journal;
    companion_s3_cota_decision_authorize_fn authorize;
    companion_s3_cota_decision_write_allowed_fn write_allowed;
    const char *namespace_name;
    void *context;
    nvs_handle_t handle;
    uint8_t pending_slot;
    bool initialized;
    bool has_handle;
    bool writable;
    bool pending;
} companion_s3_cota_decision_nvs_t;

/* Read-only open is allowed with NULL authorization callbacks. Saving requires
 * both callbacks to be bound to independently observed target facts. */
bool companion_s3_cota_decision_nvs_open(companion_s3_cota_decision_nvs_t *target,
                                         companion_s3_cota_decision_authorize_fn authorize,
                                         companion_s3_cota_decision_write_allowed_fn write_allowed,
                                         void *context);
/* The successor uses a separate protected journal, leaving its predecessor intact. */
bool companion_s3_cota_decision_nvs_open_successor(
    companion_s3_cota_decision_nvs_t *target, companion_s3_cota_decision_authorize_fn authorize,
    companion_s3_cota_decision_write_allowed_fn write_allowed, void *context);
void companion_s3_cota_decision_nvs_close(companion_s3_cota_decision_nvs_t *target);
bool companion_s3_cota_decision_nvs_save(companion_s3_cota_decision_nvs_t *target,
                                         const uint8_t body[COMPANION_S3_COTA_DECISION_BODY_BYTES]);
/* Returns the decision ID only for the exact validated, durable CJD1 body.
 * Digest = SHA256("COTA-JOINT-DECISION-V1\0" || body). */
bool companion_s3_cota_decision_nvs_read_matching(
    const companion_s3_cota_decision_nvs_t *target,
    const uint8_t expected[COMPANION_S3_COTA_DECISION_BODY_BYTES], uint8_t digest[32]);

#endif
