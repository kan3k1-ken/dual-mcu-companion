#include "biometric_auth.h"

#include <stddef.h>

static companion_biometric_auth_result_t reject(companion_biometric_auth_reason_t reason) {
    return (companion_biometric_auth_result_t){.authorized = false, .reason = reason};
}

companion_biometric_auth_result_t
companion_biometric_authenticate(const companion_biometric_auth_request_t *request) {
    if (request == NULL) {
        return reject(COMPANION_BIOMETRIC_REASON_INVALID_INPUT);
    }
    if (request->physical_confirmation) {
        return (companion_biometric_auth_result_t){
            .authorized = true, .reason = COMPANION_BIOMETRIC_REASON_PHYSICAL_FALLBACK};
    }
    if (request->face_confidence_per_mille > COMPANION_BIOMETRIC_CONFIDENCE_SCALE ||
        request->voice_confidence_per_mille > COMPANION_BIOMETRIC_CONFIDENCE_SCALE) {
        return reject(COMPANION_BIOMETRIC_REASON_INVALID_INPUT);
    }
    if (!request->face_enrolled) {
        return reject(COMPANION_BIOMETRIC_REASON_FACE_REQUIRED);
    }
    if (!request->voice_enrolled) {
        return reject(COMPANION_BIOMETRIC_REASON_VOICE_REQUIRED);
    }
    if (request->face_confidence_per_mille < COMPANION_BIOMETRIC_MIN_CONFIDENCE ||
        request->voice_confidence_per_mille < COMPANION_BIOMETRIC_MIN_CONFIDENCE) {
        return reject(COMPANION_BIOMETRIC_REASON_CONFIDENCE_TOO_LOW);
    }
    if (!request->same_session) {
        return reject(COMPANION_BIOMETRIC_REASON_SESSION_MISMATCH);
    }
    if (request->session_age_ms > COMPANION_BIOMETRIC_MAX_SESSION_AGE_MS) {
        return reject(COMPANION_BIOMETRIC_REASON_SESSION_EXPIRED);
    }
    return (companion_biometric_auth_result_t){.authorized = true,
                                               .reason = COMPANION_BIOMETRIC_REASON_OK};
}
