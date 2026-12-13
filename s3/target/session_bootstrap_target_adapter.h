#ifndef COMPANION_S3_SESSION_BOOTSTRAP_TARGET_ADAPTER_H
#define COMPANION_S3_SESSION_BOOTSTRAP_TARGET_ADAPTER_H

#include "session_bootstrap.h"

#include <stdbool.h>
#include <stdint.h>

typedef bool (*companion_s3_session_bootstrap_acquire_facts_fn)(
    void *context, companion_role_t requested_role, companion_biometric_auth_request_t *biometric,
    bool *mobile_administrator_grant);

typedef bool (*companion_s3_session_bootstrap_next_id_fn)(void *context, uint32_t *session_id);

#define COMPANION_S3_SESSION_ID_SOURCE_MAX_ATTEMPTS (4U)

/* A target-owned entropy callback supplies one 32-bit candidate. It must not
 * derive values from LAN, BLE, camera, microphone, or PWA input. */
typedef uint32_t (*companion_s3_session_id_entropy_fn)(void *context);

typedef struct {
    void *context;
    companion_s3_session_id_entropy_fn entropy;
    uint32_t last_session_id;
    bool initialized;
} companion_s3_session_id_source_t;

/* Initializes a source used by the target session-bootstrap callback. */
bool companion_s3_session_id_source_init(companion_s3_session_id_source_t *source,
                                         companion_s3_session_id_entropy_fn entropy, void *context);

/* Produces a nonzero ID which differs from the immediately preceding issued
 * value. A depleted or invalid entropy source clears output and fails closed. */
bool companion_s3_session_id_source_next(companion_s3_session_id_source_t *source,
                                         uint32_t *session_id);

typedef struct {
    void *context;
    companion_s3_session_bootstrap_acquire_facts_fn acquire_facts;
    companion_s3_session_bootstrap_next_id_fn next_session_id;
} companion_s3_session_bootstrap_target_adapter_config_t;

typedef struct {
    void *context;
    companion_s3_session_bootstrap_acquire_facts_fn acquire_facts;
    companion_s3_session_bootstrap_next_id_fn next_session_id;
    bool initialized;
} companion_s3_session_bootstrap_target_adapter_t;

/**
 * Owner: the S3 target lifecycle. Both callbacks must be target-owned trusted
 * adapters. The fact callback may obtain camera/microphone/mobile facts but
 * must not accept those facts from PWA JSON; the ID callback must use a target
 * CSPRNG. Return/error: false for missing callbacks. Call context: target task
 * or host-test; not an ISR. Blocking: defined by callback implementation.
 */
bool companion_s3_session_bootstrap_target_adapter_init(
    companion_s3_session_bootstrap_target_adapter_t *adapter,
    const companion_s3_session_bootstrap_target_adapter_config_t *config);

/**
 * Owner: the S3 trusted session-bootstrap adapter. It emits a grant only after
 * the injected fact and random-ID sources succeed and application admission
 * accepts the requested role. Rejection clears the caller-owned grant. No raw
 * biometric fact is retained, serialized, logged, sent over UART, or exposed
 * to the PWA. Call context: target task or host-test; not an ISR. Blocking:
 * defined by callback implementation; this wrapper itself does not block.
 */
bool companion_s3_session_bootstrap_target_adapter_issue(
    companion_s3_session_bootstrap_target_adapter_t *adapter, companion_role_t requested_role,
    uint32_t issued_at_ms, companion_s3_session_grant_t *grant);

#endif
