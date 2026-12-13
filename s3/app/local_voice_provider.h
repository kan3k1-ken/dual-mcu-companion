#ifndef COMPANION_S3_LOCAL_VOICE_PROVIDER_H
#define COMPANION_S3_LOCAL_VOICE_PROVIDER_H

#include <stdbool.h>
#include <stdint.h>

#define COMPANION_LOCAL_VOICE_MAX_AUDIO_MS (5000U)
#define COMPANION_LOCAL_VOICE_MAX_TRANSCRIPT_BYTES (512U)
#define COMPANION_LOCAL_VOICE_MAX_RESPONSE_BYTES (1024U)
#define COMPANION_LOCAL_VOICE_MAX_TURNS (4U)

typedef enum {
    COMPANION_LOCAL_VOICE_REASON_OK = 0,
    COMPANION_LOCAL_VOICE_REASON_INVALID_INPUT,
    COMPANION_LOCAL_VOICE_REASON_MODEL_UNAVAILABLE,
    COMPANION_LOCAL_VOICE_REASON_PRIVACY_REQUIRED,
    COMPANION_LOCAL_VOICE_REASON_RESOURCE_CONFLICT,
    COMPANION_LOCAL_VOICE_REASON_AUDIO_TOO_LONG,
    COMPANION_LOCAL_VOICE_REASON_TEXT_TOO_LARGE,
    COMPANION_LOCAL_VOICE_REASON_TURN_LIMIT,
    COMPANION_LOCAL_VOICE_REASON_OFFLINE_UNSUPPORTED
} companion_local_voice_reason_t;

typedef enum {
    COMPANION_LOCAL_VOICE_ACTOR_UNKNOWN = 0,
    COMPANION_LOCAL_VOICE_ACTOR_USER
} companion_local_voice_actor_t;
typedef enum {
    COMPANION_LOCAL_VOICE_DECISION_REJECT = 0,
    COMPANION_LOCAL_VOICE_DECISION_ACCEPT
} companion_local_voice_decision_t;
typedef enum {
    COMPANION_LOCAL_VOICE_AVAILABILITY_UNAVAILABLE = 0,
    COMPANION_LOCAL_VOICE_AVAILABILITY_DEGRADED,
    COMPANION_LOCAL_VOICE_AVAILABILITY_AVAILABLE
} companion_local_voice_availability_t;
typedef enum {
    COMPANION_LOCAL_VOICE_MODE_OFFLINE = 0,
    COMPANION_LOCAL_VOICE_MODE_DEGRADED,
    COMPANION_LOCAL_VOICE_MODE_ONLINE
} companion_local_voice_mode_t;
typedef enum {
    COMPANION_LOCAL_VOICE_INTENT_LOCAL_NON_CAPTURE = 0,
    COMPANION_LOCAL_VOICE_INTENT_REMOTE,
    COMPANION_LOCAL_VOICE_INTENT_CAPTURE,
    COMPANION_LOCAL_VOICE_INTENT_LOCAL_FEEDBACK
} companion_local_voice_intent_t;
typedef enum {
    COMPANION_LOCAL_VOICE_PRIVACY_UNKNOWN = 0,
    COMPANION_LOCAL_VOICE_PRIVACY_AUTHORIZED,
    COMPANION_LOCAL_VOICE_PRIVACY_DISABLED,
    COMPANION_LOCAL_VOICE_PRIVACY_EXPIRED,
    COMPANION_LOCAL_VOICE_PRIVACY_REVOKED
} companion_local_voice_privacy_state_t;
typedef enum {
    COMPANION_LOCAL_VOICE_RESOURCE_VOICE = 0,
    COMPANION_LOCAL_VOICE_RESOURCE_VISION,
    COMPANION_LOCAL_VOICE_RESOURCE_IMAGE_UPLOAD
} companion_local_voice_resource_t;

typedef struct {
    uint32_t token;
    uintptr_t instance_id;
    uint32_t owner;
    companion_local_voice_resource_t resource;
} companion_local_voice_reservation_t;

typedef struct {
    companion_local_voice_reservation_t active_reservation;
    uint32_t next_token;
    uintptr_t instance_id;
} companion_local_voice_provider_t;

typedef struct {
    uint32_t request_id;
    companion_local_voice_actor_t actor_role;
    uint32_t monotonic_timestamp_ms;
    bool model_loaded;
    companion_local_voice_mode_t mode;
    companion_local_voice_intent_t intent;
    companion_local_voice_privacy_state_t physical_privacy;
    companion_local_voice_privacy_state_t logical_privacy;
    uint32_t reservation_token;
    uintptr_t reservation_instance_id;
    uint32_t reservation_owner;
    uint32_t audio_duration_ms;
    uint32_t transcript_bytes;
    uint32_t response_capacity_bytes;
    uint32_t turn_count;
} companion_local_voice_request_t;

typedef struct {
    bool accepted;
    companion_local_voice_reason_t reason;
    uint32_t request_id;
    companion_local_voice_actor_t actor_role;
    companion_local_voice_decision_t decision;
    companion_local_voice_availability_t availability;
    uint32_t monotonic_timestamp_ms;
} companion_local_voice_result_t;

/* The caller owns the instance and must initialize it once at startup or while
 * quiescent; initialization of multiple instances must be serialized. The
 * provider's storage address is its instance identity and remains valid only
 * while that provider object remains at the same address. One task exclusively
 * owns an instance for its complete lifetime;
 * sharing one instance between tasks or calling any operation from an ISR is
 * unsupported. The owning task serializes all operations; the provider does
 * not provide internal synchronization. Calls are synchronous and non-blocking
 * and perform no I/O or allocation. The fields are provider state and must not
 * be modified by callers. */
void companion_local_voice_provider_init(companion_local_voice_provider_t *provider);

/* The owning task supplies a read-only request that remains valid for the call.
 * A NULL or invalid provider/request is rejected with INVALID_INPUT. */
companion_local_voice_result_t
companion_local_voice_provider_admit(const companion_local_voice_provider_t *provider,
                                     const companion_local_voice_request_t *request);

/* Fixed-capacity reservation boundary for the owning task. On success, the
 * caller owns the returned instance-scoped reservation handle until release
 * and must copy its token, instance_id, and owner unchanged into an admission
 * request. Failure leaves output unchanged. */
bool companion_local_voice_provider_reserve(companion_local_voice_provider_t *provider,
                                            uint32_t owner,
                                            companion_local_voice_resource_t resource,
                                            companion_local_voice_reservation_t *reservation);

/* A NULL or stale reservation is ignored. Release is synchronous and non-blocking. */
void companion_local_voice_provider_release(companion_local_voice_provider_t *provider,
                                            const companion_local_voice_reservation_t *reservation);

#endif
