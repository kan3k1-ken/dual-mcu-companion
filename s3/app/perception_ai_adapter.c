#include "perception_ai_adapter.h"

#include <stddef.h>

static companion_s3_perception_result_t reject(companion_s3_perception_reason_t reason) {
    return (companion_s3_perception_result_t){.accepted = false, .reason = reason};
}

static bool valid_provider(companion_s3_perception_provider_t provider) {
    return provider >= COMPANION_S3_PERCEPTION_PROVIDER_REPLAY &&
           provider < COMPANION_S3_PERCEPTION_PROVIDER_COUNT;
}

static bool valid_source(companion_s3_perception_source_t source) {
    return source >= COMPANION_S3_PERCEPTION_SOURCE_CAMERA &&
           source < COMPANION_S3_PERCEPTION_SOURCE_COUNT;
}

static bool valid_kind(companion_s3_perception_kind_t kind) {
    return kind >= COMPANION_S3_PERCEPTION_FACE && kind < COMPANION_S3_PERCEPTION_COUNT;
}

static bool provider_supports_observation(companion_s3_perception_provider_t provider,
                                          companion_s3_perception_source_t source,
                                          companion_s3_perception_kind_t kind) {
    if (!valid_provider(provider) || !valid_source(source) || !valid_kind(kind)) {
        return false;
    }
    switch (provider) {
    case COMPANION_S3_PERCEPTION_PROVIDER_REPLAY:
        return true;
    case COMPANION_S3_PERCEPTION_PROVIDER_ESP_SR:
        return source == COMPANION_S3_PERCEPTION_SOURCE_MICROPHONE &&
               kind == COMPANION_S3_PERCEPTION_AFFECT;
    case COMPANION_S3_PERCEPTION_PROVIDER_ESP_DL:
        return source == COMPANION_S3_PERCEPTION_SOURCE_CAMERA;
    case COMPANION_S3_PERCEPTION_PROVIDER_LOCAL_MODEL:
        return source == COMPANION_S3_PERCEPTION_SOURCE_REPLAY &&
               (kind == COMPANION_S3_PERCEPTION_AFFECT ||
                kind == COMPANION_S3_PERCEPTION_SCENE_EVENT);
    case COMPANION_S3_PERCEPTION_PROVIDER_ONLINE:
        return source == COMPANION_S3_PERCEPTION_SOURCE_CAMERA ||
               source == COMPANION_S3_PERCEPTION_SOURCE_MICROPHONE;
    case COMPANION_S3_PERCEPTION_PROVIDER_COUNT:
    default:
        return false;
    }
}

void companion_s3_perception_gate_init(companion_s3_perception_gate_t *gate) {
    if (gate != NULL) {
        for (uint32_t i = 0U; i < COMPANION_S3_PERCEPTION_SOURCE_COUNT; ++i) {
            gate->last_event_id[i] = 0U;
        }
    }
}

companion_s3_perception_result_t
companion_s3_perception_admit(companion_s3_perception_gate_t *gate,
                              const companion_s3_perception_event_t *event, uint32_t now_ms) {
    uint32_t age;

    if (gate == NULL || event == NULL || !valid_source(event->source) || !valid_kind(event->kind) ||
        event->event_id == 0U || event->ttl_ms == 0U ||
        event->ttl_ms > COMPANION_S3_PERCEPTION_MAX_TTL_MS || event->confidence > 1000U) {
        return reject(COMPANION_S3_PERCEPTION_INVALID_INPUT);
    }
    if (event->privacy != COMPANION_S3_PERCEPTION_PRIVACY_AUTHORIZED) {
        return reject(COMPANION_S3_PERCEPTION_PRIVACY_REJECTED);
    }
    if (event->identity_authority_claimed || event->physical_intent_claimed) {
        return reject(COMPANION_S3_PERCEPTION_AUTHORITY_REJECTED);
    }
    age = now_ms - event->observed_at_ms;
    if (age > event->ttl_ms || age >= 0x80000000U) {
        return reject(COMPANION_S3_PERCEPTION_STALE);
    }
    if (event->event_id <= gate->last_event_id[event->source]) {
        return reject(COMPANION_S3_PERCEPTION_DUPLICATE);
    }
    gate->last_event_id[event->source] = event->event_id;
    return (companion_s3_perception_result_t){.accepted = true,
                                              .reason = COMPANION_S3_PERCEPTION_OK};
}

bool companion_s3_perception_provider_scheduler_init(
    companion_s3_perception_provider_scheduler_t *scheduler) {
    if (scheduler == NULL) {
        return false;
    }
    *scheduler = (companion_s3_perception_provider_scheduler_t){
        .active_provider = COMPANION_S3_PERCEPTION_PROVIDER_COUNT,
    };
    scheduler->profiles[COMPANION_S3_PERCEPTION_PROVIDER_REPLAY] =
        (companion_s3_perception_provider_profile_t){
            .available = true,
            .budget_verified = true,
            .high_load = false,
        };
    return true;
}

bool companion_s3_perception_provider_configure(
    companion_s3_perception_provider_scheduler_t *scheduler,
    companion_s3_perception_provider_t provider,
    const companion_s3_perception_provider_profile_t *profile) {
    if (scheduler == NULL || profile == NULL || !valid_provider(provider) ||
        scheduler->active_provider != COMPANION_S3_PERCEPTION_PROVIDER_COUNT) {
        return false;
    }
    if (profile->available && (profile->peak_psram_bytes == 0U || profile->max_latency_ms == 0U)) {
        return false;
    }
    scheduler->profiles[provider] = *profile;
    return true;
}

companion_s3_perception_result_t
companion_s3_perception_provider_acquire(companion_s3_perception_provider_scheduler_t *scheduler,
                                         companion_s3_perception_provider_t provider,
                                         companion_s3_perception_source_t source,
                                         companion_s3_perception_kind_t kind) {
    const companion_s3_perception_provider_profile_t *profile;

    if (scheduler == NULL || !valid_provider(provider) || !valid_source(source) ||
        !valid_kind(kind)) {
        return reject(COMPANION_S3_PERCEPTION_INVALID_INPUT);
    }
    if (scheduler->active_provider != COMPANION_S3_PERCEPTION_PROVIDER_COUNT) {
        return reject(COMPANION_S3_PERCEPTION_PROVIDER_BUSY);
    }
    profile = &scheduler->profiles[provider];
    if (!profile->available) {
        return reject(COMPANION_S3_PERCEPTION_PROVIDER_UNAVAILABLE);
    }
    if (provider != COMPANION_S3_PERCEPTION_PROVIDER_REPLAY && !profile->budget_verified) {
        return reject(COMPANION_S3_PERCEPTION_PROVIDER_UNMEASURED);
    }
    if (!provider_supports_observation(provider, source, kind)) {
        return reject(COMPANION_S3_PERCEPTION_PROVIDER_KIND_MISMATCH);
    }
    scheduler->active_provider = provider;
    return (companion_s3_perception_result_t){.accepted = true,
                                              .reason = COMPANION_S3_PERCEPTION_OK};
}

bool companion_s3_perception_provider_release(
    companion_s3_perception_provider_scheduler_t *scheduler) {
    if (scheduler == NULL || scheduler->active_provider >= COMPANION_S3_PERCEPTION_PROVIDER_COUNT) {
        return false;
    }
    scheduler->active_provider = COMPANION_S3_PERCEPTION_PROVIDER_COUNT;
    return true;
}
