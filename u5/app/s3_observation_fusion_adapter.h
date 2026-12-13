#ifndef COMPANION_U5_S3_OBSERVATION_FUSION_ADAPTER_H
#define COMPANION_U5_S3_OBSERVATION_FUSION_ADAPTER_H

#include "profile_emotion_service.h"
#include "observation_protocol.h"

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    COMPANION_U5_S3_OBSERVATION_VOICE_AFFECT = 0,
    COMPANION_U5_S3_OBSERVATION_VISION_AFFECT,
    COMPANION_U5_S3_OBSERVATION_TEXT_CONTEXT,
    COMPANION_U5_S3_OBSERVATION_COUNT
} companion_u5_s3_observation_kind_t;

typedef enum {
    COMPANION_U5_S3_OBSERVATION_PRIVACY_UNKNOWN = 0,
    COMPANION_U5_S3_OBSERVATION_PRIVACY_AUTHORIZED,
    COMPANION_U5_S3_OBSERVATION_PRIVACY_REVOKED
} companion_u5_s3_observation_privacy_t;

typedef enum {
    COMPANION_U5_S3_FUSION_OK = 0,
    COMPANION_U5_S3_FUSION_INVALID_INPUT,
    COMPANION_U5_S3_FUSION_PRIVACY_REJECTED,
    COMPANION_U5_S3_FUSION_AUTHORITY_REJECTED,
    COMPANION_U5_S3_FUSION_ADMISSION_REJECTED
} companion_u5_s3_fusion_reason_t;

typedef struct {
    companion_u5_s3_observation_kind_t kind;
    companion_u5_s3_observation_privacy_t privacy;
    companion_u5_profile_key_t candidate_profile;
    uint32_t sequence;
    uint32_t event_id;
    uint32_t observed_at_ms;
    uint32_t ttl_ms;
    uint16_t confidence;
    int16_t valence;
    uint16_t arousal;
    bool identity_authority_claimed;
    bool physical_intent_claimed;
} companion_u5_s3_observation_event_t;

typedef struct {
    bool accepted;
    companion_u5_s3_fusion_reason_t reason;
    companion_u5_profile_emotion_result_t profile_result;
} companion_u5_s3_fusion_result_t;

/**
 * Owner: U5 observation boundary. Converts a CRC-verified fixed transport
 * observation into the existing U5-owned fusion input. It rejects unsupported
 * source/kind pairs and any claim of identity or physical authority. The
 * resulting event still requires companion_u5_s3_observation_fuse() before it
 * can affect a U5 profile. No transport or peripheral I/O occurs here.
 */
bool companion_u5_s3_observation_from_transport(const companion_observation_frame_t *transport,
                                                companion_u5_s3_observation_event_t *event);

companion_u5_s3_fusion_result_t
companion_u5_s3_observation_fuse(companion_u5_profile_emotion_service_t *service,
                                 const companion_u5_s3_observation_event_t *event, uint32_t now_ms);

#endif
