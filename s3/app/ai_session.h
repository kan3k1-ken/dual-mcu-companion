#ifndef COMPANION_S3_AI_SESSION_H
#define COMPANION_S3_AI_SESSION_H

#include "offline_dialogue.h"
#include "online_ai_provider.h"
#include "perception_observation_gateway.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    COMPANION_S3_AI_SESSION_OK = 0,
    COMPANION_S3_AI_SESSION_INVALID_ARGUMENT,
    COMPANION_S3_AI_SESSION_NOT_INITIALIZED,
    COMPANION_S3_AI_SESSION_PROVIDER_REJECTED,
    COMPANION_S3_AI_SESSION_DIALOGUE_REJECTED,
    COMPANION_S3_AI_SESSION_OBSERVATION_REJECTED,
    COMPANION_S3_AI_SESSION_INTENT_ENCODE_FAILED,
    COMPANION_S3_AI_SESSION_INTENT_SINK_FAILED,
    COMPANION_S3_AI_SESSION_OBSERVATION_SINK_FAILED
} companion_s3_ai_session_reason_t;

/* The sink owns the physical/network transport. This layer only supplies a
 * complete, CRC-protected frame and never performs I/O itself. */
typedef bool (*companion_s3_ai_session_intent_sink_fn)(void *context, const uint8_t *frame,
                                                       size_t frame_length, uint32_t request_id);
typedef bool (*companion_s3_ai_session_observation_sink_fn)(void *context, const uint8_t *frame,
                                                            size_t frame_length,
                                                            uint32_t request_id);

typedef struct {
    companion_s3_online_ai_provider_t *online_provider;
    companion_s3_offline_dialogue_t *offline_dialogue;
    companion_s3_perception_gate_t *perception_gate;
    void *sink_context;
    companion_s3_ai_session_intent_sink_fn emit_intent;
    companion_s3_ai_session_observation_sink_fn emit_observation;
} companion_s3_ai_session_config_t;

typedef struct {
    companion_s3_ai_session_config_t config;
    uint32_t next_sequence;
    bool initialized;
} companion_s3_ai_session_t;

typedef struct {
    bool accepted;
    companion_s3_ai_session_reason_t reason;
    uint32_t request_id;
    uint32_t sequence;
    bool reply_ready;
    bool intent_emitted;
    bool observation_emitted;
} companion_s3_ai_session_result_t;

/* Initializes the callback-only composition boundary. All owned providers,
 * gates and sinks are required so an incomplete target cannot be promoted. */
bool companion_s3_ai_session_init(companion_s3_ai_session_t *session,
                                  const companion_s3_ai_session_config_t *config);

/* Handles one authenticated/online text turn and forwards its normalized
 * high-level intent to the U5-owned arbitration boundary. */
companion_s3_ai_session_result_t
companion_s3_ai_session_submit_online(companion_s3_ai_session_t *session,
                                      const companion_s3_online_ai_request_t *request,
                                      companion_s3_online_ai_reply_t *reply);

/* Handles one already-recognized offline semantic turn and forwards the
 * bounded dialogue intent to U5. Audio capture and TTS remain target sinks. */
companion_s3_ai_session_result_t companion_s3_ai_session_submit_offline(
    companion_s3_ai_session_t *session, const companion_s3_offline_dialogue_semantic_t *semantic,
    const companion_s3_offline_dialogue_projection_t *projection, uint32_t now_ms,
    companion_s3_offline_dialogue_reply_t *reply);

/* Admits and forwards one privacy-gated affect observation to U5. */
companion_s3_ai_session_result_t
companion_s3_ai_session_submit_observation(companion_s3_ai_session_t *session,
                                           const companion_s3_perception_observation_t *observation,
                                           uint32_t now_ms);

#endif
