#ifndef COMPANION_S3_OFFLINE_INTENT_GRAMMAR_H
#define COMPANION_S3_OFFLINE_INTENT_GRAMMAR_H

#include <stdbool.h>

#include "esp_sr_voice_model_contract.h"
#include "offline_dialogue.h"

typedef struct {
    companion_s3_dialogue_act_t act;
    companion_intent_t requested_intent;
} companion_s3_offline_intent_t;

/* Converts only a validated ESP-SR model command event to the limited dialogue
 * semantics used by the local response planner. It never accepts text or raw
 * audio, performs no classification, and cannot produce an actuator payload. */
bool companion_s3_offline_intent_from_model_event(const companion_s3_esp_sr_voice_event_t *event,
                                                  companion_s3_offline_intent_t *result);

#endif
