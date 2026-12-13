#ifndef COMPANION_S3_PROVISIONING_AUTHORIZATION_H
#define COMPANION_S3_PROVISIONING_AUTHORIZATION_H

#include "session_bootstrap.h"

#include <stdbool.h>
#include <stdint.h>

#define COMPANION_S3_PROVISIONING_MAX_SESSION_AGE_MS (300000U)

typedef enum {
    COMPANION_S3_PROVISIONING_AUTHORIZATION_OK = 0,
    COMPANION_S3_PROVISIONING_AUTHORIZATION_INVALID_INPUT,
    COMPANION_S3_PROVISIONING_AUTHORIZATION_ADMIN_REQUIRED,
    COMPANION_S3_PROVISIONING_AUTHORIZATION_SESSION_MISMATCH,
    COMPANION_S3_PROVISIONING_AUTHORIZATION_SESSION_EXPIRED
} companion_s3_provisioning_authorization_reason_t;

typedef struct {
    uint32_t session_id;
    uint32_t issued_at_ms;
    bool authorized;
} companion_s3_provisioning_authorization_t;

typedef struct {
    bool authorized;
    companion_s3_provisioning_authorization_reason_t reason;
    companion_s3_provisioning_authorization_t authorization;
} companion_s3_provisioning_authorization_result_t;

/*
 * Validates a target-issued grant against the current target-owned session
 * state before a credential mutation. Callers must obtain `grant` from the
 * trusted bootstrap adapter; HTTP/PWA payloads must never construct it. This
 * pure function performs no storage, network, biometric, or privilege grant.
 */
companion_s3_provisioning_authorization_result_t
companion_s3_provisioning_authorize(const companion_s3_session_grant_t *grant,
                                    companion_role_t current_role, uint32_t current_session_id,
                                    uint32_t now_ms);

/* Target NVS adapters use this to reject an absent/rejected authorization. */
bool companion_s3_provisioning_authorization_is_valid(
    const companion_s3_provisioning_authorization_t *authorization);

#endif
