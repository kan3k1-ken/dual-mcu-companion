#include "s3_observation_fusion_adapter.h"

#include <stddef.h>

static companion_u5_s3_fusion_result_t rejected(companion_u5_s3_fusion_reason_t reason) {
    return (companion_u5_s3_fusion_result_t){
        .accepted = false,
        .reason = reason,
        .profile_result = {.accepted = false, .reason = COMPANION_U5_PROFILE_REASON_NULL_ARGUMENT},
    };
}

static bool valid_kind(companion_u5_s3_observation_kind_t kind) {
    return kind >= COMPANION_U5_S3_OBSERVATION_VOICE_AFFECT &&
           kind < COMPANION_U5_S3_OBSERVATION_COUNT;
}

static bool kind_from_transport(companion_observation_kind_t transport_kind,
                                companion_u5_s3_observation_kind_t *kind) {
    if (kind == NULL) {
        return false;
    }
    switch (transport_kind) {
    case COMPANION_OBSERVATION_KIND_VOICE_AFFECT:
        *kind = COMPANION_U5_S3_OBSERVATION_VOICE_AFFECT;
        return true;
    case COMPANION_OBSERVATION_KIND_VISION_AFFECT:
        *kind = COMPANION_U5_S3_OBSERVATION_VISION_AFFECT;
        return true;
    case COMPANION_OBSERVATION_KIND_TEXT_CONTEXT:
        *kind = COMPANION_U5_S3_OBSERVATION_TEXT_CONTEXT;
        return true;
    case COMPANION_OBSERVATION_KIND_COUNT:
    default:
        return false;
    }
}

static bool source_kind_is_supported(companion_observation_source_t source,
                                     companion_observation_kind_t kind) {
    if (source >= COMPANION_OBSERVATION_SOURCE_COUNT || kind >= COMPANION_OBSERVATION_KIND_COUNT) {
        return false;
    }
    if (source == COMPANION_OBSERVATION_SOURCE_CAMERA) {
        return kind == COMPANION_OBSERVATION_KIND_VISION_AFFECT;
    }
    if (source == COMPANION_OBSERVATION_SOURCE_MICROPHONE) {
        return kind == COMPANION_OBSERVATION_KIND_VOICE_AFFECT;
    }
    return source == COMPANION_OBSERVATION_SOURCE_REPLAY;
}

bool companion_u5_s3_observation_from_transport(const companion_observation_frame_t *transport,
                                                companion_u5_s3_observation_event_t *event) {
    companion_u5_s3_observation_kind_t kind;

    if (transport == NULL || event == NULL ||
        transport->source >= COMPANION_OBSERVATION_SOURCE_COUNT ||
        !source_kind_is_supported(transport->source, transport->kind) ||
        transport->privacy != COMPANION_OBSERVATION_PRIVACY_AUTHORIZED ||
        transport->identity_authority_claimed || transport->physical_intent_claimed ||
        !kind_from_transport(transport->kind, &kind)) {
        return false;
    }
    *event = (companion_u5_s3_observation_event_t){
        .kind = kind,
        .privacy = (companion_u5_s3_observation_privacy_t)transport->privacy,
        .sequence = transport->sequence,
        .event_id = transport->event_id,
        .observed_at_ms = transport->observed_at_ms,
        .ttl_ms = transport->ttl_ms,
        .confidence = transport->confidence,
        .valence = transport->valence,
        .arousal = transport->arousal,
    };
    event->candidate_profile.length = COMPANION_U5_PROFILE_IDENTITY_KEY_SIZE;
    for (size_t index = 0U; index < COMPANION_U5_PROFILE_IDENTITY_KEY_SIZE; ++index) {
        event->candidate_profile.bytes[index] = transport->candidate_profile[index];
    }
    return true;
}

static companion_u5_profile_source_t source_for(companion_u5_s3_observation_kind_t kind) {
    switch (kind) {
    case COMPANION_U5_S3_OBSERVATION_VOICE_AFFECT:
        return COMPANION_U5_PROFILE_SOURCE_VOICE;
    case COMPANION_U5_S3_OBSERVATION_VISION_AFFECT:
        return COMPANION_U5_PROFILE_SOURCE_VISION;
    case COMPANION_U5_S3_OBSERVATION_TEXT_CONTEXT:
        return COMPANION_U5_PROFILE_SOURCE_TEXT;
    case COMPANION_U5_S3_OBSERVATION_COUNT:
    default:
        return COMPANION_U5_PROFILE_SOURCE_COUNT;
    }
}

static bool timestamp_current(const companion_u5_s3_observation_event_t *event, uint32_t now_ms) {
    const uint32_t elapsed = now_ms - event->observed_at_ms;

    return elapsed < COMPANION_MAX_MONOTONIC_INTERVAL_MS && elapsed <= event->ttl_ms;
}

companion_u5_s3_fusion_result_t
companion_u5_s3_observation_fuse(companion_u5_profile_emotion_service_t *service,
                                 const companion_u5_s3_observation_event_t *event,
                                 uint32_t now_ms) {
    companion_u5_profile_observation_t observation;
    companion_u5_profile_emotion_result_t profile_result;

    if (service == NULL || event == NULL || !valid_kind(event->kind) || event->event_id == 0U ||
        event->ttl_ms == 0U || event->confidence > 1000U ||
        event->candidate_profile.length != COMPANION_U5_PROFILE_IDENTITY_KEY_SIZE ||
        event->ttl_ms > COMPANION_OBSERVATION_MAX_TTL_MS) {
        return rejected(COMPANION_U5_S3_FUSION_INVALID_INPUT);
    }
    if (event->privacy != COMPANION_U5_S3_OBSERVATION_PRIVACY_AUTHORIZED) {
        return rejected(COMPANION_U5_S3_FUSION_PRIVACY_REJECTED);
    }
    if (event->identity_authority_claimed || event->physical_intent_claimed) {
        return rejected(COMPANION_U5_S3_FUSION_AUTHORITY_REJECTED);
    }
    if (!timestamp_current(event, now_ms)) {
        return rejected(COMPANION_U5_S3_FUSION_ADMISSION_REJECTED);
    }

    observation = (companion_u5_profile_observation_t){
        .identity = event->candidate_profile,
        .source = source_for(event->kind),
        .confidence = event->confidence,
        .valence = event->valence,
        .arousal = event->arousal,
        .observed_at_ms = event->observed_at_ms,
        .observation_id = event->event_id,
    };
    profile_result = companion_u5_profile_emotion_observe(service, &observation, now_ms);
    return (companion_u5_s3_fusion_result_t){
        .accepted = profile_result.accepted,
        .reason = profile_result.accepted ? COMPANION_U5_S3_FUSION_OK
                                          : COMPANION_U5_S3_FUSION_ADMISSION_REJECTED,
        .profile_result = profile_result,
    };
}
