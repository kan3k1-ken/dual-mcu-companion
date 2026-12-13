#include "biometric_fact_provider.h"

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

static bool valid_config(const companion_s3_biometric_fact_provider_config_t *config) {
    return config != NULL && config->read_face != NULL && config->read_voice != NULL &&
           config->read_monotonic_ms != NULL;
}

static bool valid_role(companion_role_t role) {
    return role == COMPANION_ROLE_TEMPORARY || role == COMPANION_ROLE_MEMBER ||
           role == COMPANION_ROLE_ADMINISTRATOR;
}

static bool fact_matches_active_session(const companion_s3_biometric_target_fact_t *fact,
                                        uint32_t session_id, uint32_t session_started_ms,
                                        uint32_t now_ms) {
    if (fact == NULL || fact->capture_session_id == 0U || fact->capture_session_id != session_id ||
        fact->confidence_per_mille > COMPANION_BIOMETRIC_CONFIDENCE_SCALE ||
        fact->captured_at_ms < session_started_ms || fact->captured_at_ms > now_ms) {
        return false;
    }
    return now_ms - fact->captured_at_ms <= COMPANION_BIOMETRIC_MAX_SESSION_AGE_MS;
}

bool companion_s3_biometric_fact_provider_init(
    companion_s3_biometric_fact_provider_t *provider,
    const companion_s3_biometric_fact_provider_config_t *config) {
    if (provider == NULL) {
        return false;
    }
    *provider = (companion_s3_biometric_fact_provider_t){
        .state = COMPANION_S3_BIOMETRIC_FACT_PROVIDER_UNBOUND,
    };
    if (config == NULL) {
        return true;
    }
    if (!valid_config(config)) {
        provider->state = COMPANION_S3_BIOMETRIC_FACT_PROVIDER_FAULT;
        return false;
    }
    provider->config = *config;
    provider->state = COMPANION_S3_BIOMETRIC_FACT_PROVIDER_READY;
    return true;
}

bool companion_s3_biometric_fact_provider_begin_capture_session(
    companion_s3_biometric_fact_provider_t *provider, uint32_t capture_session_id,
    uint32_t capture_started_ms) {
    if (provider == NULL || provider->state != COMPANION_S3_BIOMETRIC_FACT_PROVIDER_READY ||
        capture_session_id == 0U) {
        return false;
    }
    provider->capture_session_id = capture_session_id;
    provider->capture_started_ms = capture_started_ms;
    provider->state = COMPANION_S3_BIOMETRIC_FACT_PROVIDER_CAPTURE_ACTIVE;
    return true;
}

void companion_s3_biometric_fact_provider_end_capture_session(
    companion_s3_biometric_fact_provider_t *provider) {
    if (provider == NULL) {
        return;
    }
    provider->capture_session_id = 0U;
    provider->capture_started_ms = 0U;
    if (provider->state == COMPANION_S3_BIOMETRIC_FACT_PROVIDER_CAPTURE_ACTIVE) {
        provider->state = COMPANION_S3_BIOMETRIC_FACT_PROVIDER_READY;
    }
}

bool companion_s3_biometric_fact_provider_acquire(companion_s3_biometric_fact_provider_t *provider,
                                                  companion_role_t requested_role,
                                                  companion_biometric_auth_request_t *biometric,
                                                  bool *mobile_administrator_proof) {
    companion_s3_biometric_target_fact_t face = {0};
    companion_s3_biometric_target_fact_t voice = {0};
    uint32_t now_ms;
    uint32_t oldest_fact_ms;
    bool proof = false;

    clear_outputs(biometric, mobile_administrator_proof);
    if (provider == NULL || biometric == NULL || mobile_administrator_proof == NULL ||
        !valid_role(requested_role) ||
        provider->state != COMPANION_S3_BIOMETRIC_FACT_PROVIDER_CAPTURE_ACTIVE ||
        provider->capture_session_id == 0U || !valid_config(&provider->config)) {
        return false;
    }
    now_ms = provider->config.read_monotonic_ms(provider->config.context);
    if (!provider->config.read_face(provider->config.context, provider->capture_session_id,
                                    &face) ||
        !provider->config.read_voice(provider->config.context, provider->capture_session_id,
                                     &voice) ||
        !fact_matches_active_session(&face, provider->capture_session_id,
                                     provider->capture_started_ms, now_ms) ||
        !fact_matches_active_session(&voice, provider->capture_session_id,
                                     provider->capture_started_ms, now_ms)) {
        return false;
    }
    if (requested_role == COMPANION_ROLE_ADMINISTRATOR) {
        if (provider->config.read_mobile_administrator_proof == NULL ||
            !provider->config.read_mobile_administrator_proof(
                provider->config.context, provider->capture_session_id, &proof) ||
            !proof) {
            return false;
        }
    }
    oldest_fact_ms =
        face.captured_at_ms < voice.captured_at_ms ? face.captured_at_ms : voice.captured_at_ms;
    *biometric = (companion_biometric_auth_request_t){
        .face_enrolled = face.enrolled,
        .voice_enrolled = voice.enrolled,
        .face_confidence_per_mille = face.confidence_per_mille,
        .voice_confidence_per_mille = voice.confidence_per_mille,
        .same_session = true,
        .session_age_ms = now_ms - oldest_fact_ms,
        .physical_confirmation = false,
    };
    *mobile_administrator_proof = proof;
    return true;
}
