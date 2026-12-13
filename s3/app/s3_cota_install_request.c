#include "s3_cota_install_request.h"

#include <string.h>

static bool nonzero_hash(const uint8_t hash[32]) {
    uint8_t value = 0U;
    for (size_t i = 0U; i < 32U; ++i) {
        value |= hash[i];
    }
    return value != 0U;
}

static bool facts_ready(const companion_s3_cota_install_facts_t *facts) {
    return facts != NULL && facts->admission_current && facts->session_established &&
           facts->identity.transaction_id != 0U && facts->identity.admission_generation != 0U &&
           facts->identity.package_bytes > 8192U &&
           facts->identity.package_bytes <= COMPANION_COTA_MAX_PACKAGE_BYTES &&
           nonzero_hash(facts->identity.package_sha256) &&
           nonzero_hash(facts->identity.manifest_sha256) &&
           nonzero_hash(facts->identity.admission_sha256) &&
           nonzero_hash(facts->identity.policy_sha256);
}

static bool identity_equal(const companion_s3_cota_install_identity_t *left,
                           const companion_s3_cota_install_identity_t *right) {
    return left->transaction_id == right->transaction_id &&
           left->admission_generation == right->admission_generation &&
           left->policy_epoch == right->policy_epoch &&
           left->package_bytes == right->package_bytes &&
           memcmp(left->package_sha256, right->package_sha256, 32U) == 0 &&
           memcmp(left->manifest_sha256, right->manifest_sha256, 32U) == 0 &&
           memcmp(left->admission_sha256, right->admission_sha256, 32U) == 0 &&
           memcmp(left->policy_sha256, right->policy_sha256, 32U) == 0;
}

bool companion_s3_cota_install_bind(companion_s3_cota_install_owner_t *owner,
                                    const companion_s3_cota_install_request_t *request,
                                    const companion_s3_cota_install_facts_t *facts,
                                    uint32_t now_ms) {
    if (owner == NULL || owner->active || request == NULL || !facts_ready(facts) ||
        (facts->stage != COMPANION_JOINT_OTA_VERIFIED &&
         facts->stage != COMPANION_JOINT_OTA_WAIT_POWER) ||
        facts->administrator != COMPANION_S3_SESSION_CHECK_CURRENT ||
        request->administrator.role != COMPANION_ROLE_ADMINISTRATOR ||
        request->administrator.session_id == 0U ||
        (uint32_t)(now_ms - request->submitted_at_ms) >= COMPANION_S3_COTA_INSTALL_REQUEST_TTL_MS ||
        request->package_bytes != facts->identity.package_bytes ||
        memcmp(request->package_sha256, facts->identity.package_sha256, 32U) != 0) {
        return false;
    }
    owner->request = *request;
    owner->identity = facts->identity;
    owner->active = true;
    return true;
}

bool companion_s3_cota_install_current(companion_s3_cota_install_owner_t *owner,
                                       const companion_s3_cota_install_facts_t *facts,
                                       uint32_t now_ms) {
    if (owner == NULL) {
        return false;
    }
    if (!owner->active || !facts_ready(facts) ||
        (facts->stage != COMPANION_JOINT_OTA_VERIFIED &&
         facts->stage != COMPANION_JOINT_OTA_WAIT_POWER &&
         !(facts->stage == COMPANION_JOINT_OTA_S3_TRIAL && facts->successor_activation &&
           facts->same_staging_backend)) ||
        (facts->administrator != COMPANION_S3_SESSION_CHECK_CURRENT &&
         facts->administrator != COMPANION_S3_SESSION_CHECK_BUSY) ||
        !identity_equal(&owner->identity, &facts->identity)) {
        companion_s3_cota_install_invalidate(owner);
        return false;
    }
    const uint32_t lifetime = (facts->stage == COMPANION_JOINT_OTA_WAIT_POWER ||
                               facts->stage == COMPANION_JOINT_OTA_S3_TRIAL) &&
                                      facts->same_staging_backend
                                  ? COMPANION_S3_COTA_INSTALL_WORK_TTL_MS
                                  : COMPANION_S3_COTA_INSTALL_REQUEST_TTL_MS;
    if ((uint32_t)(now_ms - owner->request.submitted_at_ms) >= lifetime) {
        companion_s3_cota_install_invalidate(owner);
        return false;
    }
    return facts->administrator == COMPANION_S3_SESSION_CHECK_CURRENT;
}

void companion_s3_cota_install_invalidate(companion_s3_cota_install_owner_t *owner) {
    if (owner != NULL) {
        memset(owner, 0, sizeof(*owner));
    }
}
