#include "perception_observation_gateway.h"

#include <stddef.h>

static bool source_fusion_kind_is_supported(companion_s3_perception_source_t source,
                                            companion_observation_kind_t kind) {
    if (source < COMPANION_S3_PERCEPTION_SOURCE_CAMERA ||
        source >= COMPANION_S3_PERCEPTION_SOURCE_COUNT ||
        kind < COMPANION_OBSERVATION_KIND_VOICE_AFFECT ||
        kind >= COMPANION_OBSERVATION_KIND_COUNT) {
        return false;
    }
    if (source == COMPANION_S3_PERCEPTION_SOURCE_CAMERA) {
        return kind == COMPANION_OBSERVATION_KIND_VISION_AFFECT;
    }
    if (source == COMPANION_S3_PERCEPTION_SOURCE_MICROPHONE) {
        return kind == COMPANION_OBSERVATION_KIND_VOICE_AFFECT;
    }
    return source == COMPANION_S3_PERCEPTION_SOURCE_REPLAY;
}

static bool observation_is_encodable(const companion_s3_perception_observation_t *observation,
                                     const uint8_t *bytes, size_t bytes_capacity) {
    return observation != NULL && bytes != NULL &&
           bytes_capacity >= COMPANION_OBSERVATION_FRAME_SIZE &&
           observation->perception_kind == COMPANION_S3_PERCEPTION_AFFECT &&
           source_fusion_kind_is_supported(observation->source, observation->fusion_kind) &&
           observation->event_id != 0U && observation->ttl_ms != 0U &&
           observation->ttl_ms <= COMPANION_OBSERVATION_MAX_TTL_MS &&
           observation->confidence <= 1000U && observation->valence >= -1000 &&
           observation->valence <= 1000 && observation->arousal <= 1000U;
}

size_t companion_s3_perception_observation_encode(
    companion_s3_perception_gate_t *gate, const companion_s3_perception_observation_t *observation,
    uint32_t now_ms, uint32_t sequence, uint8_t *bytes, size_t bytes_capacity) {
    companion_s3_perception_event_t event;
    companion_observation_frame_t frame;

    if (gate == NULL || !observation_is_encodable(observation, bytes, bytes_capacity)) {
        return 0U;
    }
    event = (companion_s3_perception_event_t){
        .source = observation->source,
        .kind = observation->perception_kind,
        .privacy = observation->privacy,
        .event_id = observation->event_id,
        .observed_at_ms = observation->observed_at_ms,
        .ttl_ms = observation->ttl_ms,
        .confidence = observation->confidence,
        .identity_authority_claimed = observation->identity_authority_claimed,
        .physical_intent_claimed = observation->physical_intent_claimed,
    };
    if (!companion_s3_perception_admit(gate, &event, now_ms).accepted) {
        return 0U;
    }
    frame = (companion_observation_frame_t){
        .sequence = sequence,
        .event_id = observation->event_id,
        .observed_at_ms = observation->observed_at_ms,
        .ttl_ms = observation->ttl_ms,
        .confidence = observation->confidence,
        .source = (companion_observation_source_t)observation->source,
        .kind = observation->fusion_kind,
        .privacy = (companion_observation_privacy_t)observation->privacy,
        .valence = observation->valence,
        .arousal = observation->arousal,
    };
    for (size_t index = 0U; index < COMPANION_OBSERVATION_PROFILE_SIZE; ++index) {
        frame.candidate_profile[index] = observation->candidate_profile[index];
    }
    return companion_observation_encode(&frame, bytes, bytes_capacity);
}
