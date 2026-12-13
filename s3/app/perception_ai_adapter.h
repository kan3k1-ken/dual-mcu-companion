#ifndef COMPANION_S3_PERCEPTION_AI_ADAPTER_H
#define COMPANION_S3_PERCEPTION_AI_ADAPTER_H

#include <stdbool.h>
#include <stdint.h>

#define COMPANION_S3_PERCEPTION_MAX_TTL_MS (5000U)

typedef enum {
    COMPANION_S3_PERCEPTION_SOURCE_CAMERA = 0,
    COMPANION_S3_PERCEPTION_SOURCE_MICROPHONE,
    COMPANION_S3_PERCEPTION_SOURCE_REPLAY,
    COMPANION_S3_PERCEPTION_SOURCE_COUNT
} companion_s3_perception_source_t;

typedef enum {
    COMPANION_S3_PERCEPTION_FACE = 0,
    COMPANION_S3_PERCEPTION_IDENTITY_CANDIDATE,
    COMPANION_S3_PERCEPTION_AFFECT,
    COMPANION_S3_PERCEPTION_SCENE_EVENT,
    COMPANION_S3_PERCEPTION_TRACKING,
    COMPANION_S3_PERCEPTION_COUNT
} companion_s3_perception_kind_t;

typedef enum {
    COMPANION_S3_PERCEPTION_PRIVACY_UNKNOWN = 0,
    COMPANION_S3_PERCEPTION_PRIVACY_AUTHORIZED,
    COMPANION_S3_PERCEPTION_PRIVACY_REVOKED
} companion_s3_perception_privacy_t;

typedef enum {
    COMPANION_S3_PERCEPTION_OK = 0,
    COMPANION_S3_PERCEPTION_INVALID_INPUT,
    COMPANION_S3_PERCEPTION_PRIVACY_REJECTED,
    COMPANION_S3_PERCEPTION_STALE,
    COMPANION_S3_PERCEPTION_DUPLICATE,
    COMPANION_S3_PERCEPTION_AUTHORITY_REJECTED,
    COMPANION_S3_PERCEPTION_PROVIDER_UNAVAILABLE,
    COMPANION_S3_PERCEPTION_PROVIDER_UNMEASURED,
    COMPANION_S3_PERCEPTION_PROVIDER_BUSY,
    COMPANION_S3_PERCEPTION_PROVIDER_KIND_MISMATCH
} companion_s3_perception_reason_t;

typedef struct {
    companion_s3_perception_source_t source;
    companion_s3_perception_kind_t kind;
    companion_s3_perception_privacy_t privacy;
    uint32_t event_id;
    uint32_t observed_at_ms;
    uint32_t ttl_ms;
    uint16_t confidence;
    bool identity_authority_claimed;
    bool physical_intent_claimed;
} companion_s3_perception_event_t;

typedef struct {
    uint32_t last_event_id[COMPANION_S3_PERCEPTION_SOURCE_COUNT];
} companion_s3_perception_gate_t;

typedef struct {
    bool accepted;
    companion_s3_perception_reason_t reason;
} companion_s3_perception_result_t;

typedef enum {
    COMPANION_S3_PERCEPTION_PROVIDER_REPLAY = 0,
    COMPANION_S3_PERCEPTION_PROVIDER_ESP_SR,
    COMPANION_S3_PERCEPTION_PROVIDER_ESP_DL,
    COMPANION_S3_PERCEPTION_PROVIDER_LOCAL_MODEL,
    COMPANION_S3_PERCEPTION_PROVIDER_ONLINE,
    COMPANION_S3_PERCEPTION_PROVIDER_COUNT
} companion_s3_perception_provider_t;

typedef struct {
    bool available;
    bool budget_verified;
    bool high_load;
    uint32_t peak_psram_bytes;
    uint32_t max_latency_ms;
} companion_s3_perception_provider_profile_t;

typedef struct {
    companion_s3_perception_provider_t active_provider;
    companion_s3_perception_provider_profile_t profiles[COMPANION_S3_PERCEPTION_PROVIDER_COUNT];
} companion_s3_perception_provider_scheduler_t;

void companion_s3_perception_gate_init(companion_s3_perception_gate_t *gate);
companion_s3_perception_result_t
companion_s3_perception_admit(companion_s3_perception_gate_t *gate,
                              const companion_s3_perception_event_t *event, uint32_t now_ms);

/**
 * Establishes the provider boundary. Replay is the only provider available
 * by default because it has no physical or model-resource dependency. Every
 * target provider must be configured with a measured budget before use.
 */
bool companion_s3_perception_provider_scheduler_init(
    companion_s3_perception_provider_scheduler_t *scheduler);

/**
 * Publishes one provider's availability and measured resource facts. This is
 * a software admission record; it does not probe hardware or infer a model
 * measurement. An unavailable profile may contain zero budget fields.
 */
bool companion_s3_perception_provider_configure(
    companion_s3_perception_provider_scheduler_t *scheduler,
    companion_s3_perception_provider_t provider,
    const companion_s3_perception_provider_profile_t *profile);

/**
 * Acquires one provider for one bounded observation. Only one provider may be
 * active at a time, so camera, microphone, local-model and online inference
 * cannot silently overlap. The caller must release it after producing or
 * rejecting the structured observation.
 */
companion_s3_perception_result_t
companion_s3_perception_provider_acquire(companion_s3_perception_provider_scheduler_t *scheduler,
                                         companion_s3_perception_provider_t provider,
                                         companion_s3_perception_source_t source,
                                         companion_s3_perception_kind_t kind);

/** Releases the active provider reservation and returns to the idle state. */
bool companion_s3_perception_provider_release(
    companion_s3_perception_provider_scheduler_t *scheduler);

#endif
