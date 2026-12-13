#ifndef COMPANION_S3_COTA_FIRST_SELECTION_H
#define COMPANION_S3_COTA_FIRST_SELECTION_H

#include "cota_package.h"
#include "s3_cota_snapshot.h"

typedef struct {
    companion_cota_policy_t policy;
    uint8_t source_sha256[2][32];
    uint32_t source_counter[2];
} companion_s3_cota_first_source_t;

/* The U5 receipt time is the low 32 bits of S3-local monotonic time, not the
 * U5 wire timestamp; now_ms retains all 64 bits for local image freshness.
 * Both snapshots must be inactive, confirmed, trust-matched source images.
 * A new upgrade requires each confirmed source counter to equal its floor.
 * This prepares no key material, authorization, durable binding or Flash grant.
 * The caller binds keys from protected trust and remeasures both sources before
 * committing a selected package. Output is unchanged on failure. */
bool companion_s3_cota_first_source_prepare(const companion_s3_cota_snapshot_t *u5,
                                            uint32_t u5_received_at_ms,
                                            const companion_s3_cota_snapshot_t *s3,
                                            const char *environment, uint32_t trust_epoch,
                                            const uint8_t trust_sha256[32], uint64_t now_ms,
                                            companion_s3_cota_first_source_t *out);

/* Like first-source preparation but require the confirmed peer to name the
 * exact nonzero binding. The target separately checks durable install state,
 * then compares the measured source facts with its persisted admission. */
bool companion_s3_cota_bound_source_prepare(const companion_s3_cota_snapshot_t *u5,
                                            uint32_t u5_received_at_ms,
                                            const companion_s3_cota_snapshot_t *s3,
                                            const char *environment, uint32_t trust_epoch,
                                            const uint8_t trust_sha256[32], uint64_t now_ms,
                                            uint32_t transaction, const uint8_t package_sha256[32],
                                            companion_s3_cota_first_source_t *out);

/* The caller has verified the same completed transaction in protected local
 * storage and a fresh authenticated U5 session. Unlike pre-install resume,
 * the retained decision is required on U5. */
bool companion_s3_cota_terminal_source_prepare(
    const companion_s3_cota_snapshot_t *u5, uint32_t u5_received_at_ms,
    const companion_s3_cota_snapshot_t *s3, const char *environment, uint32_t trust_epoch,
    const uint8_t trust_sha256[32], uint64_t now_ms, uint32_t transaction,
    const uint8_t package_sha256[32], const uint8_t decision_sha256[32],
    companion_s3_cota_first_source_t *out);

/* Ignore observation timestamps but require every source/policy identity used
 * by the package verifier and durable admission to remain identical. */
bool companion_s3_cota_first_source_equal(const companion_s3_cota_first_source_t *left,
                                          const companion_s3_cota_first_source_t *right);

#endif
