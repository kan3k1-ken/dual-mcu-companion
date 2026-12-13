#include "ai_session.h"

#include "intent_gateway.h"

#include <string.h>

#define COMPANION_S3_AI_SESSION_FRAME_CAPACITY (COMPANION_OBSERVATION_FRAME_SIZE)
#define COMPANION_S3_AI_SESSION_OFFLINE_DEADLINE_MS (1000U)

static companion_s3_ai_session_result_t result_for(const companion_s3_ai_session_t *session,
                                                   uint32_t request_id,
                                                   companion_s3_ai_session_reason_t reason) {
    companion_s3_ai_session_result_t result = {
        .accepted = false,
        .reason = reason,
        .request_id = request_id,
    };
    if (session != NULL) {
        result.sequence = session->next_sequence;
    }
    return result;
}

static bool session_ready(const companion_s3_ai_session_t *session) {
    return session != NULL && session->initialized && session->config.online_provider != NULL &&
           session->config.offline_dialogue != NULL && session->config.perception_gate != NULL &&
           session->config.emit_intent != NULL && session->config.emit_observation != NULL;
}

static uint32_t allocate_sequence(companion_s3_ai_session_t *session) {
    uint32_t sequence = session->next_sequence;

    if (sequence == 0U) {
        sequence = 1U;
    }
    if (sequence == UINT32_MAX) {
        session->next_sequence = 1U;
    } else {
        session->next_sequence = sequence + 1U;
    }
    return sequence;
}

static companion_s3_ai_session_result_t emit_intent(companion_s3_ai_session_t *session,
                                                    uint32_t request_id, companion_intent_t intent,
                                                    uint32_t deadline_ms) {
    uint8_t frame[COMPANION_UART_INTENT_FRAME_SIZE];
    const uint32_t sequence = allocate_sequence(session);
    const size_t frame_length = companion_s3_intent_gateway_encode(
        intent, sequence, deadline_ms, request_id, frame, sizeof(frame));
    companion_s3_ai_session_result_t result = {
        .accepted = false,
        .reason = COMPANION_S3_AI_SESSION_INTENT_ENCODE_FAILED,
        .request_id = request_id,
        .sequence = sequence,
    };

    if (frame_length != sizeof(frame)) {
        return result;
    }
    if (!session->config.emit_intent(session->config.sink_context, frame, frame_length,
                                     request_id)) {
        result.reason = COMPANION_S3_AI_SESSION_INTENT_SINK_FAILED;
        return result;
    }
    result.accepted = true;
    result.reason = COMPANION_S3_AI_SESSION_OK;
    result.intent_emitted = true;
    return result;
}

bool companion_s3_ai_session_init(companion_s3_ai_session_t *session,
                                  const companion_s3_ai_session_config_t *config) {
    if (session == NULL || config == NULL || config->online_provider == NULL ||
        config->offline_dialogue == NULL || config->perception_gate == NULL ||
        config->emit_intent == NULL || config->emit_observation == NULL) {
        return false;
    }
    (void)memset(session, 0, sizeof(*session));
    session->config = *config;
    session->next_sequence = 1U;
    session->initialized = true;
    return true;
}

companion_s3_ai_session_result_t
companion_s3_ai_session_submit_online(companion_s3_ai_session_t *session,
                                      const companion_s3_online_ai_request_t *request,
                                      companion_s3_online_ai_reply_t *reply) {
    companion_s3_online_ai_result_t provider_result;
    companion_s3_ai_session_result_t result;

    if (!session_ready(session)) {
        return result_for(session, request == NULL ? 0U : request->request_id,
                          session == NULL || !session->initialized
                              ? COMPANION_S3_AI_SESSION_NOT_INITIALIZED
                              : COMPANION_S3_AI_SESSION_INVALID_ARGUMENT);
    }
    if (request == NULL || reply == NULL) {
        return result_for(session, request == NULL ? 0U : request->request_id,
                          COMPANION_S3_AI_SESSION_INVALID_ARGUMENT);
    }
    provider_result =
        companion_s3_online_ai_provider_request(session->config.online_provider, request, reply);
    if (!provider_result.accepted) {
        return result_for(session, request->request_id, COMPANION_S3_AI_SESSION_PROVIDER_REJECTED);
    }
    if (!reply->requires_u5_arbitration) {
        return (companion_s3_ai_session_result_t){
            .accepted = true,
            .reason = COMPANION_S3_AI_SESSION_OK,
            .request_id = request->request_id,
            .sequence = session->next_sequence,
            .reply_ready = true,
        };
    }
    result = emit_intent(session, request->request_id, reply->intent, request->deadline_ms);
    result.reply_ready = true;
    return result;
}

companion_s3_ai_session_result_t companion_s3_ai_session_submit_offline(
    companion_s3_ai_session_t *session, const companion_s3_offline_dialogue_semantic_t *semantic,
    const companion_s3_offline_dialogue_projection_t *projection, uint32_t now_ms,
    companion_s3_offline_dialogue_reply_t *reply) {
    companion_s3_ai_session_result_t result;

    if (!session_ready(session)) {
        return result_for(session, semantic == NULL ? 0U : semantic->request_id,
                          session == NULL || !session->initialized
                              ? COMPANION_S3_AI_SESSION_NOT_INITIALIZED
                              : COMPANION_S3_AI_SESSION_INVALID_ARGUMENT);
    }
    if (semantic == NULL || projection == NULL || reply == NULL) {
        return result_for(session, semantic == NULL ? 0U : semantic->request_id,
                          COMPANION_S3_AI_SESSION_INVALID_ARGUMENT);
    }
    if (!companion_s3_offline_dialogue_handle(session->config.offline_dialogue, semantic,
                                              projection, now_ms, reply)) {
        return result_for(session, semantic->request_id, COMPANION_S3_AI_SESSION_DIALOGUE_REJECTED);
    }
    result = emit_intent(session, semantic->request_id, reply->intent,
                         now_ms + COMPANION_S3_AI_SESSION_OFFLINE_DEADLINE_MS);
    result.reply_ready = true;
    return result;
}

companion_s3_ai_session_result_t
companion_s3_ai_session_submit_observation(companion_s3_ai_session_t *session,
                                           const companion_s3_perception_observation_t *observation,
                                           uint32_t now_ms) {
    uint8_t frame[COMPANION_S3_AI_SESSION_FRAME_CAPACITY];
    companion_s3_ai_session_result_t result;

    if (!session_ready(session)) {
        return result_for(session, observation == NULL ? 0U : observation->event_id,
                          session == NULL || !session->initialized
                              ? COMPANION_S3_AI_SESSION_NOT_INITIALIZED
                              : COMPANION_S3_AI_SESSION_INVALID_ARGUMENT);
    }
    if (observation == NULL) {
        return result_for(session, 0U, COMPANION_S3_AI_SESSION_INVALID_ARGUMENT);
    }
    const uint32_t sequence = allocate_sequence(session);
    const size_t frame_length = companion_s3_perception_observation_encode(
        session->config.perception_gate, observation, now_ms, sequence, frame, sizeof(frame));

    if (frame_length != COMPANION_OBSERVATION_FRAME_SIZE) {
        return result_for(session, observation->event_id,
                          COMPANION_S3_AI_SESSION_OBSERVATION_REJECTED);
    }
    result = (companion_s3_ai_session_result_t){
        .accepted = false,
        .reason = COMPANION_S3_AI_SESSION_OBSERVATION_SINK_FAILED,
        .request_id = observation->event_id,
        .sequence = sequence,
    };
    if (!session->config.emit_observation(session->config.sink_context, frame, frame_length,
                                          observation->event_id)) {
        return result;
    }
    result.accepted = true;
    result.reason = COMPANION_S3_AI_SESSION_OK;
    result.observation_emitted = true;
    return result;
}
