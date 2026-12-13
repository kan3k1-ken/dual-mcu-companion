#ifndef COMPANION_S3_COTA_SNAPSHOT_H
#define COMPANION_S3_COTA_SNAPSHOT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_S3_COTA_SNAPSHOT_BYTES 288U
#define COMPANION_S3_COTA_SNAPSHOT_STRING_BYTES 32U
#define COMPANION_S3_COTA_SNAPSHOT_HASH_BYTES 32U
#define COMPANION_S3_COTA_SNAPSHOT_VERSION_LEGACY 1U
#define COMPANION_S3_COTA_SNAPSHOT_VERSION 2U
#define COMPANION_S3_COTA_SNAPSHOT_FRESH_MS 2000U

enum {
    COMPANION_S3_COTA_SNAPSHOT_FLAG_VALID = 1U << 0,
    COMPANION_S3_COTA_SNAPSHOT_FLAG_CONFIRMED = 1U << 1,
    COMPANION_S3_COTA_SNAPSHOT_FLAG_TRUST_PRESENT = 1U << 2,
    COMPANION_S3_COTA_SNAPSHOT_FLAG_DECISION_PRESENT = 1U << 3,
    COMPANION_S3_COTA_SNAPSHOT_FLAG_ACTIVE = 1U << 4,
    COMPANION_S3_COTA_SNAPSHOT_FLAG_CANDIDATE_RUNNING = 1U << 5
};

typedef struct {
    uint16_t flags;
    uint8_t boot_slot;
    uint8_t trial_attempts;
    bool candidate_running;
    uint32_t security_counter;
    uint32_t rollback_floor;
    uint32_t trust_epoch;
    uint32_t active_transaction;
    uint64_t observed_timestamp_ms;
    uint8_t image_sha256[COMPANION_S3_COTA_SNAPSHOT_HASH_BYTES];
    uint8_t trust_sha256[COMPANION_S3_COTA_SNAPSHOT_HASH_BYTES];
    uint8_t active_package_sha256[COMPANION_S3_COTA_SNAPSHOT_HASH_BYTES];
    uint8_t durable_decision_sha256[COMPANION_S3_COTA_SNAPSHOT_HASH_BYTES];
    char hardware[COMPANION_S3_COTA_SNAPSHOT_STRING_BYTES];
    char version[COMPANION_S3_COTA_SNAPSHOT_STRING_BYTES];
} companion_s3_cota_snapshot_t;

typedef struct {
    uint32_t transaction;
    uint32_t security_counter;
    uint32_t rollback_floor;
    uint32_t trust_epoch;
    uint8_t image_sha256[COMPANION_S3_COTA_SNAPSHOT_HASH_BYTES];
    uint8_t trust_sha256[COMPANION_S3_COTA_SNAPSHOT_HASH_BYTES];
    uint8_t package_sha256[COMPANION_S3_COTA_SNAPSHOT_HASH_BYTES];
    char hardware[COMPANION_S3_COTA_SNAPSHOT_STRING_BYTES];
    char version[COMPANION_S3_COTA_SNAPSHOT_STRING_BYTES];
} companion_s3_cota_image_expected_t;

typedef companion_s3_cota_image_expected_t companion_s3_cota_candidate_expected_t;
typedef companion_s3_cota_image_expected_t companion_s3_cota_source_expected_t;

/* Wire format is fixed-size and never uses native struct layout. All
 * validation is fail-closed; the snapshot is descriptive and not itself an
 * authorization or signature. */
bool companion_s3_cota_snapshot_encode(const companion_s3_cota_snapshot_t *snapshot, uint8_t *wire,
                                       size_t capacity, size_t *length);
bool companion_s3_cota_snapshot_decode(const uint8_t *wire, size_t length,
                                       companion_s3_cota_snapshot_t *snapshot);
bool companion_s3_cota_snapshot_validate(const companion_s3_cota_snapshot_t *snapshot);
/* Match a fresh target-produced unconfirmed candidate to durable local
 * admission. A matching snapshot is image evidence, never health or power. */
bool companion_s3_cota_snapshot_matches_candidate(
    const companion_s3_cota_snapshot_t *snapshot,
    const companion_s3_cota_candidate_expected_t *expected, uint64_t now_ms);

/* Exact confirmed source readback for the pre-install old-pair gate. It does
 * not prove authorization, compatibility, stable power or physical binding. */
bool companion_s3_cota_snapshot_matches_source(
    const companion_s3_cota_snapshot_t *snapshot,
    const companion_s3_cota_source_expected_t *expected, uint64_t now_ms);

#endif
