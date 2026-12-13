#ifndef COMPANION_S3_BIOMETRIC_AUTH_H
#define COMPANION_S3_BIOMETRIC_AUTH_H

#include <stdbool.h>
#include <stdint.h>

#define COMPANION_BIOMETRIC_CONFIDENCE_SCALE 1000U
#define COMPANION_BIOMETRIC_MIN_CONFIDENCE 950U
#define COMPANION_BIOMETRIC_MAX_SESSION_AGE_MS 30000U

typedef enum {
    COMPANION_BIOMETRIC_REASON_OK = 0,
    COMPANION_BIOMETRIC_REASON_FACE_REQUIRED,
    COMPANION_BIOMETRIC_REASON_VOICE_REQUIRED,
    COMPANION_BIOMETRIC_REASON_CONFIDENCE_TOO_LOW,
    COMPANION_BIOMETRIC_REASON_SESSION_MISMATCH,
    COMPANION_BIOMETRIC_REASON_SESSION_EXPIRED,
    COMPANION_BIOMETRIC_REASON_INVALID_INPUT,
    COMPANION_BIOMETRIC_REASON_PHYSICAL_FALLBACK
} companion_biometric_auth_reason_t;

typedef struct {
    bool face_enrolled;
    bool voice_enrolled;
    uint16_t face_confidence_per_mille;
    uint16_t voice_confidence_per_mille;
    bool same_session;
    uint32_t session_age_ms;
    bool physical_confirmation;
} companion_biometric_auth_request_t;

typedef struct {
    bool authorized;
    companion_biometric_auth_reason_t reason;
} companion_biometric_auth_result_t;

/*
 * Hardware-independent admission contract for sensitive operations.
 * Recognition providers supply enrollment and confidence facts; this
 * function performs no I/O, allocation, cryptography, or physical action.
 */
companion_biometric_auth_result_t
companion_biometric_authenticate(const companion_biometric_auth_request_t *request);

#endif
