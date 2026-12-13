#ifndef COMPANION_S3_COTA_S3_STAGING_BINDING_H
#define COMPANION_S3_COTA_S3_STAGING_BINDING_H

#include "joint_ota_coordinator.h"

#include <stdbool.h>
#include <stdint.h>

/* Facts are snapshots from the serialized admission/read owners. The helper
 * does not verify the container or perform any target Flash operation. */
typedef struct {
    uint32_t transaction_id;
    uint32_t package_bytes;
    uint8_t package_sha256[32];
    uint8_t manifest_sha256[32];
    uint8_t policy_sha256[32];
    bool admission_bound;
    bool admission_revalidated;
    bool package_reader_ready;
    bool backend_idle;
    bool physical_binding_verified;
    bool stable_power;
    bool u5_safe;
} companion_s3_cota_s3_staging_facts_t;

/* Return true only when the existing S3 backend may be called for staging.
 * Backend package verification and target-owned security facts remain the
 * final authority before erase/write. */
bool companion_s3_cota_s3_stage_allowed(const companion_joint_ota_t *coordinator,
                                        const companion_s3_cota_s3_staging_facts_t *facts);

#endif
