#include "ai_target_composition.h"

#include <string.h>

static companion_s3_ai_session_result_t unavailable_result(void) {
    return (companion_s3_ai_session_result_t){
        .accepted = false,
        .reason = COMPANION_S3_AI_SESSION_NOT_INITIALIZED,
    };
}

bool companion_s3_ai_target_composition_init(
    companion_s3_ai_target_composition_t *composition,
    const companion_s3_ai_target_composition_config_t *config) {
    companion_s3_ai_session_config_t session_config;

    if (composition == NULL || config == NULL || config->online_provider == NULL ||
        config->emit_intent == NULL || config->emit_observation == NULL) {
        return false;
    }
    (void)memset(composition, 0, sizeof(*composition));
    composition->config = *config;
    companion_s3_offline_dialogue_init(&composition->offline_dialogue);
    companion_s3_perception_gate_init(&composition->perception_gate);
    session_config = (companion_s3_ai_session_config_t){
        .online_provider = config->online_provider,
        .offline_dialogue = &composition->offline_dialogue,
        .perception_gate = &composition->perception_gate,
        .sink_context = config->sink_context,
        .emit_intent = config->emit_intent,
        .emit_observation = config->emit_observation,
    };
    if (!companion_s3_ai_session_init(&composition->session, &session_config)) {
        return false;
    }
    composition->initialized = true;
    return true;
}

companion_s3_ai_session_result_t
companion_s3_ai_target_composition_submit_online(companion_s3_ai_target_composition_t *composition,
                                                 const companion_s3_online_ai_request_t *request,
                                                 companion_s3_online_ai_reply_t *reply) {
    if (composition == NULL || !composition->initialized) {
        return unavailable_result();
    }
    return companion_s3_ai_session_submit_online(&composition->session, request, reply);
}

companion_s3_ai_session_result_t companion_s3_ai_target_composition_submit_offline(
    companion_s3_ai_target_composition_t *composition,
    const companion_s3_offline_dialogue_semantic_t *semantic,
    const companion_s3_offline_dialogue_projection_t *projection, uint32_t now_ms,
    companion_s3_offline_dialogue_reply_t *reply) {
    if (composition == NULL || !composition->initialized) {
        return unavailable_result();
    }
    return companion_s3_ai_session_submit_offline(&composition->session, semantic, projection,
                                                  now_ms, reply);
}

companion_s3_ai_session_result_t companion_s3_ai_target_composition_submit_observation(
    companion_s3_ai_target_composition_t *composition,
    const companion_s3_perception_observation_t *observation, uint32_t now_ms) {
    if (composition == NULL || !composition->initialized) {
        return unavailable_result();
    }
    return companion_s3_ai_session_submit_observation(&composition->session, observation, now_ms);
}
