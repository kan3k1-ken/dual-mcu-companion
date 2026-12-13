#ifndef COMPANION_S3_COTA_FLOOR_NVS_H
#define COMPANION_S3_COTA_FLOOR_NVS_H

#include "s3_cota_floor_journal.h"

#include "nvs.h"

typedef struct {
    companion_s3_cota_floor_journal_t journal;
    nvs_handle_t handle;
    uint8_t pending_slot;
    bool has_handle;
    bool writable;
    bool pending;
    bool initialized;
} companion_s3_cota_floor_nvs_t;

/* Only encrypted NVS with two already-provisioned, valid floor records opens.
 * No runtime path initializes, repairs or decrements the protected floor. */
bool companion_s3_cota_floor_nvs_open(companion_s3_cota_floor_nvs_t *target);
void companion_s3_cota_floor_nvs_close(companion_s3_cota_floor_nvs_t *target);
bool companion_s3_cota_floor_nvs_snapshot(companion_s3_cota_floor_nvs_t *target,
                                          companion_s3_cota_floor_snapshot_t *snapshot);
bool companion_s3_cota_floor_nvs_advance(companion_s3_cota_floor_nvs_t *target,
                                         uint32_t expected_floor, uint32_t next_floor,
                                         uint32_t transaction_id, const uint8_t decision_sha256[32],
                                         companion_s3_cota_floor_authorize_fn authorize,
                                         void *authorize_context,
                                         companion_s3_cota_floor_snapshot_t *snapshot);

#endif
