#include "offline_intent_grammar.h"

#include <stddef.h>

static void reject(companion_s3_offline_intent_t *result) {
    *result = (companion_s3_offline_intent_t){
        .act = COMPANION_S3_DIALOGUE_UNKNOWN,
        .requested_intent = COMPANION_INTENT_STOP,
    };
}

bool companion_s3_offline_intent_from_model_event(const companion_s3_esp_sr_voice_event_t *event,
                                                  companion_s3_offline_intent_t *result) {
    if (result == NULL) {
        return false;
    }
    reject(result);
    if (event == NULL || event->kind != COMPANION_S3_ESP_SR_VOICE_EVENT_COMMAND ||
        event->confidence_milli == 0U || event->confidence_milli > 1000U) {
        return false;
    }

    switch (event->intent) {
    case COMPANION_INTENT_STATUS_REQUEST:
        result->act = COMPANION_S3_DIALOGUE_STATUS;
        break;
    case COMPANION_INTENT_SPEAK:
        result->act = COMPANION_S3_DIALOGUE_GREETING;
        break;
    case COMPANION_INTENT_DANCE:
    case COMPANION_INTENT_STOP:
    case COMPANION_INTENT_LOOK_AT:
    case COMPANION_INTENT_MOVE_LINEAR:
    case COMPANION_INTENT_TURN:
    case COMPANION_INTENT_POSE:
    case COMPANION_INTENT_PHOTO_REQUEST:
    case COMPANION_INTENT_HOME_REQUEST:
        result->act = COMPANION_S3_DIALOGUE_SAFE_ACTION;
        break;
    default:
        return false;
    }
    result->requested_intent = event->intent;
    return true;
}
