#ifndef COMPANION_S3_COTA_FLOOR_JOURNAL_H
#define COMPANION_S3_COTA_FLOOR_JOURNAL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_S3_COTA_FLOOR_RECORD_BYTES 60U

typedef struct {
    uint32_t generation;
    uint32_t floor;
    uint32_t previous_floor;
    uint32_t transaction_id;
    uint8_t decision_sha256[32];
} companion_s3_cota_floor_record_t;

typedef struct {
    companion_s3_cota_floor_record_t record;
    uint8_t slot;
} companion_s3_cota_floor_snapshot_t;

typedef struct {
    void *context;
    bool (*read)(const void *context, uint8_t slot, uint8_t *bytes, size_t length);
    bool (*write)(void *context, uint8_t slot, const uint8_t *bytes, size_t length);
    bool (*sync)(void *context, uint8_t slot);
} companion_s3_cota_floor_backend_t;

typedef bool (*companion_s3_cota_floor_authorize_fn)(
    void *context, const companion_s3_cota_floor_record_t *current,
    const companion_s3_cota_floor_record_t *next);

typedef struct {
    companion_s3_cota_floor_backend_t backend;
    bool initialized;
    bool faulted;
} companion_s3_cota_floor_journal_t;

/* Initial provisioning must install two identical generation-one records with
 * the independently verified running image counter. Open never creates a
 * missing floor. The format is not a substitute for protected provisioning. */
bool companion_s3_cota_floor_record_encode(const companion_s3_cota_floor_record_t *record,
                                           uint8_t bytes[COMPANION_S3_COTA_FLOOR_RECORD_BYTES]);
bool companion_s3_cota_floor_record_decode(
    const uint8_t bytes[COMPANION_S3_COTA_FLOOR_RECORD_BYTES],
    companion_s3_cota_floor_record_t *record);
bool companion_s3_cota_floor_journal_load(const companion_s3_cota_floor_backend_t *backend,
                                          companion_s3_cota_floor_snapshot_t *snapshot);
bool companion_s3_cota_floor_journal_init(companion_s3_cota_floor_journal_t *journal,
                                          const companion_s3_cota_floor_backend_t *backend);
bool companion_s3_cota_floor_journal_snapshot(companion_s3_cota_floor_journal_t *journal,
                                              companion_s3_cota_floor_snapshot_t *snapshot);
/* A later paired-confirmation owner must provide the actual-image/decision
 * authorization. Uncertain writes latch fault until a fresh boot/reopen. */
bool companion_s3_cota_floor_journal_advance(companion_s3_cota_floor_journal_t *journal,
                                             uint32_t expected_floor, uint32_t next_floor,
                                             uint32_t transaction_id,
                                             const uint8_t decision_sha256[32],
                                             companion_s3_cota_floor_authorize_fn authorize,
                                             void *authorize_context,
                                             companion_s3_cota_floor_snapshot_t *snapshot);

#endif
