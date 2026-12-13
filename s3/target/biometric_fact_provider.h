#ifndef COMPANION_S3_BIOMETRIC_FACT_PROVIDER_H
#define COMPANION_S3_BIOMETRIC_FACT_PROVIDER_H

#include "agent_state.h"
#include "biometric_auth.h"

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    COMPANION_S3_BIOMETRIC_FACT_PROVIDER_UNBOUND = 0,
    COMPANION_S3_BIOMETRIC_FACT_PROVIDER_READY,
    COMPANION_S3_BIOMETRIC_FACT_PROVIDER_CAPTURE_ACTIVE,
    COMPANION_S3_BIOMETRIC_FACT_PROVIDER_FAULT,
} companion_s3_biometric_fact_provider_state_t;

/* A target-only recognizer adapter reports one enrolled identity candidate.
 * This is deliberately not an HTTP/PWA representation and contains neither
 * an identifier nor image/audio data. */
typedef struct {
    uint32_t capture_session_id;
    uint32_t captured_at_ms;
    bool enrolled;
    uint16_t confidence_per_mille;
} companion_s3_biometric_target_fact_t;

typedef bool (*companion_s3_biometric_read_fact_fn)(void *context, uint32_t capture_session_id,
                                                    companion_s3_biometric_target_fact_t *fact);
typedef bool (*companion_s3_biometric_read_mobile_proof_fn)(void *context,
                                                            uint32_t capture_session_id,
                                                            bool *proof);
typedef uint32_t (*companion_s3_biometric_read_monotonic_ms_fn)(void *context);

typedef struct {
    void *context;
    companion_s3_biometric_read_fact_fn read_face;
    companion_s3_biometric_read_fact_fn read_voice;
    /* This is a separate, verified mobile-account proof callback. Face and
     * voice candidates must never be converted into this proof. */
    companion_s3_biometric_read_mobile_proof_fn read_mobile_administrator_proof;
    companion_s3_biometric_read_monotonic_ms_fn read_monotonic_ms;
} companion_s3_biometric_fact_provider_config_t;

typedef struct {
    companion_s3_biometric_fact_provider_state_t state;
    companion_s3_biometric_fact_provider_config_t config;
    uint32_t capture_session_id;
    uint32_t capture_started_ms;
} companion_s3_biometric_fact_provider_t;

/* A NULL config creates an explicitly unavailable provider. It is useful for
 * a board image that does not yet include a reviewed ESP-WHO/voiceprint
 * adapter: all acquisition remains fail-closed rather than consuming LAN data. */
bool companion_s3_biometric_fact_provider_init(
    companion_s3_biometric_fact_provider_t *provider,
    const companion_s3_biometric_fact_provider_config_t *config);

/* The privacy/session owner begins a short-lived local capture session before
 * any recognizer callback is read. This function is task-only and performs no
 * camera, microphone, network, storage, or allocation operation itself. */
bool companion_s3_biometric_fact_provider_begin_capture_session(
    companion_s3_biometric_fact_provider_t *provider, uint32_t capture_session_id,
    uint32_t capture_started_ms);

void companion_s3_biometric_fact_provider_end_capture_session(
    companion_s3_biometric_fact_provider_t *provider);

/* Produces the existing policy input only from paired target-owned callbacks.
 * Invalid, stale, mismatched, unbound, or unavailable facts clear all outputs
 * and return false. Administrator proof remains false unless its distinct
 * target callback succeeds during an administrator request. */
bool companion_s3_biometric_fact_provider_acquire(companion_s3_biometric_fact_provider_t *provider,
                                                  companion_role_t requested_role,
                                                  companion_biometric_auth_request_t *biometric,
                                                  bool *mobile_administrator_proof);

#endif
