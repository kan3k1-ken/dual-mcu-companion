#include "session_bootstrap_target_adapter.h"

#include <stddef.h>

static void clear_grant(companion_s3_session_grant_t *grant) {
    if (grant != NULL) {
        *grant = (companion_s3_session_grant_t){
            .role = COMPANION_ROLE_UNKNOWN,
            .session_id = 0U,
            .started_ms = 0U,
            .temporary_photo_granted = false,
        };
    }
}

bool companion_s3_session_id_source_init(companion_s3_session_id_source_t *source,
                                         companion_s3_session_id_entropy_fn entropy,
                                         void *context) {
    if (source == NULL) {
        return false;
    }
    *source = (companion_s3_session_id_source_t){0};
    if (entropy == NULL) {
        return false;
    }
    source->context = context;
    source->entropy = entropy;
    source->initialized = true;
    return true;
}

bool companion_s3_session_id_source_next(companion_s3_session_id_source_t *source,
                                         uint32_t *session_id) {
    uint32_t candidate;

    if (session_id != NULL) {
        *session_id = 0U;
    }
    if (source == NULL || session_id == NULL || !source->initialized || source->entropy == NULL) {
        return false;
    }
    for (uint32_t attempt = 0U; attempt < COMPANION_S3_SESSION_ID_SOURCE_MAX_ATTEMPTS; ++attempt) {
        candidate = source->entropy(source->context);
        if (candidate != 0U && candidate != source->last_session_id) {
            source->last_session_id = candidate;
            *session_id = candidate;
            return true;
        }
    }
    return false;
}

bool companion_s3_session_bootstrap_target_adapter_init(
    companion_s3_session_bootstrap_target_adapter_t *adapter,
    const companion_s3_session_bootstrap_target_adapter_config_t *config) {
    if (adapter == NULL) {
        return false;
    }
    *adapter = (companion_s3_session_bootstrap_target_adapter_t){0};
    if (config == NULL || config->acquire_facts == NULL || config->next_session_id == NULL) {
        return false;
    }
    *adapter = (companion_s3_session_bootstrap_target_adapter_t){
        .context = config->context,
        .acquire_facts = config->acquire_facts,
        .next_session_id = config->next_session_id,
        .initialized = true,
    };
    return true;
}

bool companion_s3_session_bootstrap_target_adapter_issue(
    companion_s3_session_bootstrap_target_adapter_t *adapter, companion_role_t requested_role,
    uint32_t issued_at_ms, companion_s3_session_grant_t *grant) {
    companion_biometric_auth_request_t biometric = {0};
    companion_s3_session_bootstrap_request_t request = {0};
    companion_s3_session_bootstrap_result_t result;
    bool mobile_administrator_grant = false;
    uint32_t session_id = 0U;

    clear_grant(grant);
    if (adapter == NULL || grant == NULL || !adapter->initialized ||
        adapter->acquire_facts == NULL || adapter->next_session_id == NULL ||
        !adapter->acquire_facts(adapter->context, requested_role, &biometric,
                                &mobile_administrator_grant) ||
        !adapter->next_session_id(adapter->context, &session_id)) {
        return false;
    }

    request = (companion_s3_session_bootstrap_request_t){
        .server_session_id = session_id,
        .requested_role = requested_role,
        .biometric = biometric,
        .mobile_administrator_grant = mobile_administrator_grant,
        .temporary_photo_granted = false,
        .issued_at_ms = issued_at_ms,
    };
    result = companion_s3_session_bootstrap_admit(&request);
    if (!result.accepted) {
        return false;
    }
    *grant = result.grant;
    return true;
}
