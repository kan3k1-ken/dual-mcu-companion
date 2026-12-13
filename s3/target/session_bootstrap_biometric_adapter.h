#ifndef COMPANION_S3_SESSION_BOOTSTRAP_BIOMETRIC_ADAPTER_H
#define COMPANION_S3_SESSION_BOOTSTRAP_BIOMETRIC_ADAPTER_H

#include "biometric_fact_provider.h"
#include "session_bootstrap_target_adapter.h"

#include <stdbool.h>
#include <stdint.h>

typedef uint32_t (*companion_s3_session_bootstrap_read_monotonic_ms_fn)(void *context);

typedef struct {
    companion_s3_biometric_fact_provider_t *provider;
    companion_s3_session_id_source_t *capture_ids;
    companion_s3_session_bootstrap_read_monotonic_ms_fn read_monotonic_ms;
    void *monotonic_context;
    bool initialized;
} companion_s3_session_bootstrap_biometric_adapter_t;

/*
 * Owner: the S3 session-bootstrap task. This adapter opens one short-lived,
 * target-owned capture session, reads paired facts, and closes that session.
 * It accepts no HTTP/PWA fields, stores no raw biometric data, allocates no
 * memory, and never grants administrator authority itself. Call context is a
 * task or host-test, never an ISR; callback blocking is defined by the
 * injected provider.
 */
bool companion_s3_session_bootstrap_biometric_adapter_init(
    companion_s3_session_bootstrap_biometric_adapter_t *adapter,
    companion_s3_biometric_fact_provider_t *provider, companion_s3_session_id_source_t *capture_ids,
    companion_s3_session_bootstrap_read_monotonic_ms_fn read_monotonic_ms, void *monotonic_context);

/* Matches companion_s3_session_bootstrap_acquire_facts_fn. Outputs are always
 * cleared before any provider or capture callback is attempted. */
bool companion_s3_session_bootstrap_biometric_adapter_acquire(
    companion_s3_session_bootstrap_biometric_adapter_t *adapter, companion_role_t requested_role,
    companion_biometric_auth_request_t *biometric, bool *mobile_administrator_proof);

#endif
