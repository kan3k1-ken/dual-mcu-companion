#ifndef COMPANION_S3_COTA_DECISION_JOURNAL_H
#define COMPANION_S3_COTA_DECISION_JOURNAL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_S3_COTA_DECISION_BODY_BYTES 264U
#define COMPANION_S3_COTA_DECISION_RECORD_BYTES 288U

typedef struct {
    uint8_t body[COMPANION_S3_COTA_DECISION_BODY_BYTES];
    uint32_t generation;
    uint8_t slot;
    bool present;
} companion_s3_cota_decision_snapshot_t;

/* Backing slots must be independent NVS keys or equivalent transactional
 * storage. Authorization checks the exact body and any prior decision against
 * fresh target-owned health, pair, power and transaction facts. */
typedef struct {
    void *context;
    bool (*read)(const void *context, uint8_t slot, uint8_t *bytes, size_t length);
    bool (*write)(void *context, uint8_t slot, const uint8_t *bytes, size_t length);
    bool (*sync)(void *context, uint8_t slot);
    bool (*authorize)(void *context, const uint8_t body[COMPANION_S3_COTA_DECISION_BODY_BYTES],
                      const companion_s3_cota_decision_snapshot_t *current);
} companion_s3_cota_decision_backend_t;

typedef struct {
    companion_s3_cota_decision_backend_t backend;
    bool initialized;
    bool faulted;
} companion_s3_cota_decision_journal_t;

bool companion_s3_cota_decision_body_validate(
    const uint8_t body[COMPANION_S3_COTA_DECISION_BODY_BYTES]);
bool companion_s3_cota_decision_record_encode(
    const uint8_t body[COMPANION_S3_COTA_DECISION_BODY_BYTES], uint32_t generation,
    uint8_t record[COMPANION_S3_COTA_DECISION_RECORD_BYTES]);
bool companion_s3_cota_decision_record_decode(
    const uint8_t record[COMPANION_S3_COTA_DECISION_RECORD_BYTES],
    uint8_t body[COMPANION_S3_COTA_DECISION_BODY_BYTES], uint32_t *generation);
bool companion_s3_cota_decision_journal_load(const companion_s3_cota_decision_backend_t *backend,
                                             companion_s3_cota_decision_snapshot_t *snapshot);
bool companion_s3_cota_decision_journal_init(companion_s3_cota_decision_journal_t *journal,
                                             const companion_s3_cota_decision_backend_t *backend);
/* Writes only after authorization, commit and exact readback. A failed IO
 * latches the owner until it is reopened and reconciled. */
bool companion_s3_cota_decision_journal_save(
    companion_s3_cota_decision_journal_t *journal,
    const uint8_t body[COMPANION_S3_COTA_DECISION_BODY_BYTES]);

#endif
