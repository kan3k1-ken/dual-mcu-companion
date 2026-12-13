#ifndef COMPANION_S3_COTA_INSTALL_REQUEST_H
#define COMPANION_S3_COTA_INSTALL_REQUEST_H

#include "cota_crypto.h"
#include "joint_ota_coordinator.h"
#include "session_bootstrap.h"

#define COMPANION_S3_COTA_INSTALL_REQUEST_TTL_MS 120000U
#define COMPANION_S3_COTA_INSTALL_WORK_TTL_MS 900000U

typedef struct {
    companion_s3_session_grant_t administrator;
    uint8_t package_sha256[32];
    uint32_t package_bytes;
    uint32_t submitted_at_ms;
} companion_s3_cota_install_request_t;

typedef struct {
    uint32_t transaction_id, admission_generation, policy_epoch, package_bytes;
    uint8_t package_sha256[32], manifest_sha256[32], admission_sha256[32], policy_sha256[32];
} companion_s3_cota_install_identity_t;

typedef struct {
    companion_s3_cota_install_identity_t identity;
    companion_joint_ota_stage_t stage;
    companion_s3_session_check_t administrator;
    bool admission_current, session_established;
    bool same_staging_backend;
    bool successor_activation;
} companion_s3_cota_install_facts_t;

typedef struct {
    companion_s3_cota_install_request_t request;
    companion_s3_cota_install_identity_t identity;
    bool active;
} companion_s3_cota_install_owner_t;

/* Zero-initialize; one main-loop owner. Facts are measured from the current
 * protected admission/coordinator and server-issued grant, never client flags.
 * Bind is volatile, exact-package and non-renewing; failed bind changes nothing.
 * No I/O, allocation, physical/image-health authority or persistent grant. */
bool companion_s3_cota_install_bind(companion_s3_cota_install_owner_t *owner,
                                    const companion_s3_cota_install_request_t *request,
                                    const companion_s3_cota_install_facts_t *facts,
                                    uint32_t now_ms);

/* A matching live backend has a bounded work window from the original request.
 * Recheck the native administrator grant every call. A busy check returns false
 * and preserves a still-current request within its original deadline. Missing,
 * revoked or expired facts, changed identity and later stages erase the request.
 * Neither restored journal state nor package selection can recreate it. */
bool companion_s3_cota_install_current(companion_s3_cota_install_owner_t *owner,
                                       const companion_s3_cota_install_facts_t *facts,
                                       uint32_t now_ms);
void companion_s3_cota_install_invalidate(companion_s3_cota_install_owner_t *owner);

#endif
