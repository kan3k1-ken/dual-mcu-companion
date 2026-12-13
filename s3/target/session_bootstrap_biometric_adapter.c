#include "session_bootstrap_biometric_adapter.h"

#include <stddef.h>

static void clear_outputs(companion_biometric_auth_request_t *biometric,
                          bool *mobile_administrator_proof) {
    if (biometric != NULL) {
        *biometric = (companion_biometric_auth_request_t){0};
    }
    if (mobile_administrator_proof != NULL) {
        *mobile_administrator_proof = false;
    }
}

bool companion_s3_session_bootstrap_biometric_adapter_init(
    companion_s3_session_bootstrap_biometric_adapter_t *adapter,
    companion_s3_biometric_fact_provider_t *provider, companion_s3_session_id_source_t *capture_ids,
    companion_s3_session_bootstrap_read_monotonic_ms_fn read_monotonic_ms,
    void *monotonic_context) {
    if (adapter == NULL) {
        return false;
    }
    *adapter = (companion_s3_session_bootstrap_biometric_adapter_t){0};
    if (provider == NULL || capture_ids == NULL || read_monotonic_ms == NULL) {
        return false;
    }
    *adapter = (companion_s3_session_bootstrap_biometric_adapter_t){
        .provider = provider,
        .capture_ids = capture_ids,
        .read_monotonic_ms = read_monotonic_ms,
        .monotonic_context = monotonic_context,
        .initialized = true,
    };
    return true;
}

bool companion_s3_session_bootstrap_biometric_adapter_acquire(
    companion_s3_session_bootstrap_biometric_adapter_t *adapter, companion_role_t requested_role,
    companion_biometric_auth_request_t *biometric, bool *mobile_administrator_proof) {
    uint32_t capture_session_id = 0U;
    uint32_t capture_started_ms;
    bool acquired;

    clear_outputs(biometric, mobile_administrator_proof);
    if (adapter == NULL || biometric == NULL || mobile_administrator_proof == NULL ||
        !adapter->initialized || adapter->provider == NULL || adapter->capture_ids == NULL ||
        adapter->read_monotonic_ms == NULL ||
        !companion_s3_session_id_source_next(adapter->capture_ids, &capture_session_id)) {
        return false;
    }
    capture_started_ms = adapter->read_monotonic_ms(adapter->monotonic_context);
    if (!companion_s3_biometric_fact_provider_begin_capture_session(
            adapter->provider, capture_session_id, capture_started_ms)) {
        return false;
    }
    acquired = companion_s3_biometric_fact_provider_acquire(adapter->provider, requested_role,
                                                            biometric, mobile_administrator_proof);
    companion_s3_biometric_fact_provider_end_capture_session(adapter->provider);
    if (!acquired) {
        clear_outputs(biometric, mobile_administrator_proof);
    }
    return acquired;
}
