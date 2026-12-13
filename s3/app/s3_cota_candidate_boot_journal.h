#ifndef COMPANION_S3_COTA_CANDIDATE_BOOT_JOURNAL_H
#define COMPANION_S3_COTA_CANDIDATE_BOOT_JOURNAL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_S3_COTA_CANDIDATE_BOOT_RECORD_BYTES 84U
#define COMPANION_S3_COTA_CANDIDATE_BOOT_MAX_ATTEMPTS 3U

typedef struct {
    uint32_t transaction_id;
    uint8_t package_sha256[32];
    uint8_t image_sha256[32];
} companion_s3_cota_candidate_boot_identity_t;

typedef struct {
    companion_s3_cota_candidate_boot_identity_t identity;
    uint8_t attempts;
} companion_s3_cota_candidate_boot_record_t;

typedef struct {
    companion_s3_cota_candidate_boot_record_t record;
    uint32_t generation;
    uint8_t slot;
    bool present;
} companion_s3_cota_candidate_boot_snapshot_t;

typedef struct {
    void *context;
    bool (*read)(const void *context, uint8_t slot, uint8_t *bytes, size_t length);
    bool (*write)(void *context, uint8_t slot, const uint8_t *bytes, size_t length);
    bool (*sync)(void *context, uint8_t slot);
} companion_s3_cota_candidate_boot_backend_t;

typedef struct {
    companion_s3_cota_candidate_boot_backend_t backend;
    bool initialized;
    bool faulted;
} companion_s3_cota_candidate_boot_journal_t;

bool companion_s3_cota_candidate_boot_record_encode(
    const companion_s3_cota_candidate_boot_record_t *record, uint32_t generation,
    uint8_t bytes[COMPANION_S3_COTA_CANDIDATE_BOOT_RECORD_BYTES]);
bool companion_s3_cota_candidate_boot_record_decode(
    const uint8_t bytes[COMPANION_S3_COTA_CANDIDATE_BOOT_RECORD_BYTES],
    companion_s3_cota_candidate_boot_record_t *record, uint32_t *generation);
bool companion_s3_cota_candidate_boot_journal_load(
    const companion_s3_cota_candidate_boot_backend_t *backend,
    companion_s3_cota_candidate_boot_snapshot_t *snapshot);
bool companion_s3_cota_candidate_boot_journal_init(
    companion_s3_cota_candidate_boot_journal_t *journal,
    const companion_s3_cota_candidate_boot_backend_t *backend);
/* The target owner calls this once per actual candidate boot, after exact
 * admission and running-image measurement. Any uncertain write faults the
 * journal for this boot; the caller must not retry it in the same boot. */
bool companion_s3_cota_candidate_boot_journal_record(
    companion_s3_cota_candidate_boot_journal_t *journal,
    const companion_s3_cota_candidate_boot_identity_t *identity, uint8_t *attempts);

#endif
