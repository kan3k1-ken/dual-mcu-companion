#ifndef COMPANION_S3_AI_TARGET_COMPOSITION_H
#define COMPANION_S3_AI_TARGET_COMPOSITION_H

#include "ai_session.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The target composition root supplies the physical transport. This module
 * only connects provider/session state and never grants U5 authority. */
typedef bool (*companion_s3_ai_target_emit_fn)(void *context, const uint8_t *frame,
                                               size_t frame_length, uint32_t request_id);

typedef struct {
    companion_s3_online_ai_provider_t *online_provider;
    void *sink_context;
    companion_s3_ai_target_emit_fn emit_intent;
    companion_s3_ai_target_emit_fn emit_observation;
} companion_s3_ai_target_composition_config_t;

typedef struct {
    companion_s3_ai_target_composition_config_t config;
    companion_s3_offline_dialogue_t offline_dialogue;
    companion_s3_perception_gate_t perception_gate;
    companion_s3_ai_session_t session;
    bool initialized;
} companion_s3_ai_target_composition_t;

bool companion_s3_ai_target_composition_init(
    companion_s3_ai_target_composition_t *composition,
    const companion_s3_ai_target_composition_config_t *config);

companion_s3_ai_session_result_t
companion_s3_ai_target_composition_submit_online(companion_s3_ai_target_composition_t *composition,
                                                 const companion_s3_online_ai_request_t *request,
                                                 companion_s3_online_ai_reply_t *reply);

companion_s3_ai_session_result_t companion_s3_ai_target_composition_submit_offline(
    companion_s3_ai_target_composition_t *composition,
    const companion_s3_offline_dialogue_semantic_t *semantic,
    const companion_s3_offline_dialogue_projection_t *projection, uint32_t now_ms,
    companion_s3_offline_dialogue_reply_t *reply);

companion_s3_ai_session_result_t companion_s3_ai_target_composition_submit_observation(
    companion_s3_ai_target_composition_t *composition,
    const companion_s3_perception_observation_t *observation, uint32_t now_ms);

#endif
