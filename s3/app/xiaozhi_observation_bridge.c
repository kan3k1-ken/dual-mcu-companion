#include "xiaozhi_observation_bridge.h"

#include <stddef.h>
#include <string.h>

#define COMPANION_S3_XIAOZHI_OBSERVATION_TTL_MS (2000U)
#define COMPANION_S3_XIAOZHI_OBSERVATION_CONFIDENCE (1000U)

static bool event_is_representable(const companion_s3_xiaozhi_server_event_t *event) {
    if (event == NULL) {
        return false;
    }
    if (event->type == COMPANION_S3_XIAOZHI_EVENT_STT ||
        event->type == COMPANION_S3_XIAOZHI_EVENT_LLM) {
        return event->text != NULL && event->text_bytes > 0U &&
               event->text_bytes <= COMPANION_S3_XIAOZHI_TEXT_MAX;
    }
    return false;
}

static uint32_t take_next_event_id(companion_s3_xiaozhi_observation_bridge_t *bridge) {
    uint32_t event_id = bridge->next_event_id;

    if (event_id == 0U) {
        event_id = 1U;
    }
    bridge->next_event_id = event_id == UINT32_MAX ? 1U : event_id + 1U;
    return event_id;
}

void companion_s3_xiaozhi_observation_bridge_init(
    companion_s3_xiaozhi_observation_bridge_t *bridge) {
    if (bridge != NULL) {
        (void)memset(bridge, 0, sizeof(*bridge));
        bridge->next_event_id = 1U;
    }
}

bool companion_s3_xiaozhi_observation_bridge_enqueue(
    companion_s3_xiaozhi_observation_bridge_t *bridge,
    const companion_s3_xiaozhi_server_event_t *event, uint32_t observed_at_ms) {
    uint8_t index;

    if (bridge == NULL || bridge->count >= COMPANION_S3_XIAOZHI_OBSERVATION_QUEUE_CAPACITY ||
        !event_is_representable(event)) {
        return false;
    }
    index =
        (uint8_t)((bridge->head + bridge->count) % COMPANION_S3_XIAOZHI_OBSERVATION_QUEUE_CAPACITY);
    bridge->pending[index] = (companion_s3_perception_observation_t){
        .source = COMPANION_S3_PERCEPTION_SOURCE_REPLAY,
        .perception_kind = COMPANION_S3_PERCEPTION_AFFECT,
        .privacy = COMPANION_S3_PERCEPTION_PRIVACY_AUTHORIZED,
        .fusion_kind = COMPANION_OBSERVATION_KIND_TEXT_CONTEXT,
        .event_id = take_next_event_id(bridge),
        .observed_at_ms = observed_at_ms,
        .ttl_ms = COMPANION_S3_XIAOZHI_OBSERVATION_TTL_MS,
        .confidence = COMPANION_S3_XIAOZHI_OBSERVATION_CONFIDENCE,
        .valence = 0,
        .arousal = 0U,
        .identity_authority_claimed = false,
        .physical_intent_claimed = false,
    };
    ++bridge->count;
    return true;
}

bool companion_s3_xiaozhi_observation_bridge_take(
    companion_s3_xiaozhi_observation_bridge_t *bridge,
    companion_s3_perception_observation_t *observation) {
    if (bridge == NULL || observation == NULL || bridge->count == 0U) {
        return false;
    }
    *observation = bridge->pending[bridge->head];
    bridge->head = (uint8_t)((bridge->head + 1U) % COMPANION_S3_XIAOZHI_OBSERVATION_QUEUE_CAPACITY);
    --bridge->count;
    return true;
}
