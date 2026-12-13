#include "s3_cota_s3_staging_binding.h"

#include <string.h>

static bool nonzero(const uint8_t *bytes, size_t length) {
    uint8_t value = 0U;
    if (bytes == NULL) {
        return false;
    }
    for (size_t index = 0U; index < length; ++index) {
        value |= bytes[index];
    }
    return value != 0U;
}

bool companion_s3_cota_s3_stage_allowed(const companion_joint_ota_t *coordinator,
                                        const companion_s3_cota_s3_staging_facts_t *facts) {
    return coordinator != NULL && facts != NULL && coordinator->initialized &&
           !coordinator->faulted && coordinator->record.stage == COMPANION_JOINT_OTA_WAIT_POWER &&
           coordinator->record.transaction_id != 0U &&
           facts->transaction_id == coordinator->record.transaction_id &&
           facts->package_bytes > 8192U &&
           nonzero(facts->package_sha256, sizeof(facts->package_sha256)) &&
           nonzero(facts->manifest_sha256, sizeof(facts->manifest_sha256)) &&
           nonzero(facts->policy_sha256, sizeof(facts->policy_sha256)) && facts->admission_bound &&
           facts->admission_revalidated && facts->package_reader_ready && facts->backend_idle &&
           facts->physical_binding_verified && facts->stable_power && facts->u5_safe &&
           memcmp(coordinator->record.manifest_sha256, facts->manifest_sha256,
                  sizeof(coordinator->record.manifest_sha256)) == 0;
}
