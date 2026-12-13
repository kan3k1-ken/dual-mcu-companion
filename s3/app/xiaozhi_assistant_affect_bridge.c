#include "xiaozhi_assistant_affect_bridge.h"

#include <string.h>

#define COMPANION_S3_XIAOZHI_ASSISTANT_AFFECT_TTL_MS (2000U)

static companion_uart_assistant_emotion_t map_emotion(companion_s3_xiaozhi_emotion_t emotion) {
    switch (emotion) {
    case COMPANION_S3_XIAOZHI_EMOTION_NEUTRAL:
        return COMPANION_UART_ASSISTANT_EMOTION_NEUTRAL;
    case COMPANION_S3_XIAOZHI_EMOTION_HAPPY:
        return COMPANION_UART_ASSISTANT_EMOTION_HAPPY;
    case COMPANION_S3_XIAOZHI_EMOTION_LAUGHING:
        return COMPANION_UART_ASSISTANT_EMOTION_LAUGHING;
    case COMPANION_S3_XIAOZHI_EMOTION_FUNNY:
        return COMPANION_UART_ASSISTANT_EMOTION_FUNNY;
    case COMPANION_S3_XIAOZHI_EMOTION_SAD:
        return COMPANION_UART_ASSISTANT_EMOTION_SAD;
    case COMPANION_S3_XIAOZHI_EMOTION_ANGRY:
        return COMPANION_UART_ASSISTANT_EMOTION_ANGRY;
    case COMPANION_S3_XIAOZHI_EMOTION_CRYING:
        return COMPANION_UART_ASSISTANT_EMOTION_CRYING;
    case COMPANION_S3_XIAOZHI_EMOTION_LOVING:
        return COMPANION_UART_ASSISTANT_EMOTION_LOVING;
    case COMPANION_S3_XIAOZHI_EMOTION_EMBARRASSED:
        return COMPANION_UART_ASSISTANT_EMOTION_EMBARRASSED;
    case COMPANION_S3_XIAOZHI_EMOTION_SURPRISED:
        return COMPANION_UART_ASSISTANT_EMOTION_SURPRISED;
    case COMPANION_S3_XIAOZHI_EMOTION_SHOCKED:
        return COMPANION_UART_ASSISTANT_EMOTION_SHOCKED;
    case COMPANION_S3_XIAOZHI_EMOTION_THINKING:
        return COMPANION_UART_ASSISTANT_EMOTION_THINKING;
    case COMPANION_S3_XIAOZHI_EMOTION_WINKING:
        return COMPANION_UART_ASSISTANT_EMOTION_WINKING;
    case COMPANION_S3_XIAOZHI_EMOTION_COOL:
        return COMPANION_UART_ASSISTANT_EMOTION_COOL;
    case COMPANION_S3_XIAOZHI_EMOTION_RELAXED:
        return COMPANION_UART_ASSISTANT_EMOTION_RELAXED;
    case COMPANION_S3_XIAOZHI_EMOTION_DELICIOUS:
        return COMPANION_UART_ASSISTANT_EMOTION_DELICIOUS;
    case COMPANION_S3_XIAOZHI_EMOTION_KISSY:
        return COMPANION_UART_ASSISTANT_EMOTION_KISSY;
    case COMPANION_S3_XIAOZHI_EMOTION_CONFIDENT:
        return COMPANION_UART_ASSISTANT_EMOTION_CONFIDENT;
    case COMPANION_S3_XIAOZHI_EMOTION_SLEEPY:
        return COMPANION_UART_ASSISTANT_EMOTION_SLEEPY;
    case COMPANION_S3_XIAOZHI_EMOTION_SILLY:
        return COMPANION_UART_ASSISTANT_EMOTION_SILLY;
    case COMPANION_S3_XIAOZHI_EMOTION_CONFUSED:
        return COMPANION_UART_ASSISTANT_EMOTION_CONFUSED;
    case COMPANION_S3_XIAOZHI_EMOTION_NONE:
    case COMPANION_S3_XIAOZHI_EMOTION_COUNT:
    default:
        return COMPANION_UART_ASSISTANT_EMOTION_NONE;
    }
}

void companion_s3_xiaozhi_assistant_affect_bridge_init(
    companion_s3_xiaozhi_assistant_affect_bridge_t *bridge) {
    if (bridge != NULL) {
        (void)memset(bridge, 0, sizeof(*bridge));
        bridge->next_sequence = 1U;
    }
}

bool companion_s3_xiaozhi_assistant_affect_bridge_enqueue(
    companion_s3_xiaozhi_assistant_affect_bridge_t *bridge,
    const companion_s3_xiaozhi_server_event_t *event) {
    companion_uart_assistant_emotion_t emotion;
    uint32_t sequence;

    if (bridge == NULL || event == NULL || event->type != COMPANION_S3_XIAOZHI_EVENT_LLM) {
        return false;
    }
    emotion = map_emotion(event->emotion);
    if (emotion == COMPANION_UART_ASSISTANT_EMOTION_NONE) {
        return false;
    }
    sequence = bridge->next_sequence == 0U ? 1U : bridge->next_sequence;
    bridge->next_sequence = sequence == UINT32_MAX ? 1U : sequence + 1U;
    bridge->pending = (companion_uart_assistant_affect_frame_t){
        .sequence = sequence,
        .ttl_ms = COMPANION_S3_XIAOZHI_ASSISTANT_AFFECT_TTL_MS,
        .state = COMPANION_UART_ASSISTANT_STATE_EMOTION,
        .emotion = emotion,
    };
    bridge->pending_valid = true;
    return true;
}

bool companion_s3_xiaozhi_assistant_affect_bridge_take(
    companion_s3_xiaozhi_assistant_affect_bridge_t *bridge,
    companion_uart_assistant_affect_frame_t *affect) {
    if (bridge == NULL || affect == NULL || !bridge->pending_valid) {
        return false;
    }
    *affect = bridge->pending;
    bridge->pending_valid = false;
    return true;
}
