#ifndef COMPANION_S3_OFFLINE_VOICE_TARGET_BACKEND_H
#define COMPANION_S3_OFFLINE_VOICE_TARGET_BACKEND_H

#include <stdbool.h>

#include "local_voice_runtime_adapter.h"
#include "esp_sr_voice_model_contract.h"

typedef enum {
    COMPANION_S3_OFFLINE_VOICE_TARGET_UNAVAILABLE = 0,
    COMPANION_S3_OFFLINE_VOICE_TARGET_READY,
    COMPANION_S3_OFFLINE_VOICE_TARGET_FAULT
} companion_s3_offline_voice_target_state_t;

typedef struct {
    uint32_t request_id;
    bool accepted;
} companion_s3_offline_voice_u5_decision_t;

typedef bool (*companion_s3_offline_voice_read_semantic_fn)(
    void *context, companion_s3_offline_dialogue_semantic_t *semantic);

typedef struct {
    void *context;
    companion_s3_offline_voice_read_semantic_fn read_semantic;
    companion_s3_dialogue_context_query_fn query_context;
    companion_s3_dialogue_tts_submit_fn submit_tts;
} companion_s3_offline_voice_target_config_t;

typedef struct {
    companion_s3_offline_voice_target_state_t state;
    companion_s3_offline_voice_target_config_t config;
    bool pending_semantic;
    bool pending_u5_decision;
    companion_s3_offline_dialogue_semantic_t semantic;
    companion_s3_offline_voice_u5_decision_t u5_decision;
} companion_s3_offline_voice_target_backend_t;

/* A NULL configuration is a valid disabled state. It is intentionally not a
 * fallback implementation: the backend cannot be ready until the owning
 * board adapter supplies ASR semantics, U5 context and TTS completion facts. */
bool companion_s3_offline_voice_target_backend_init(
    companion_s3_offline_voice_target_backend_t *backend,
    const companion_s3_offline_voice_target_config_t *config);

bool companion_s3_offline_voice_target_backend_available(
    const companion_s3_offline_voice_target_backend_t *backend);

/* Converts one validated ESP-SR command event into a bounded semantic turn.
 * The event is only queued; dialogue planning and TTS happen in the owning
 * application task through the existing runtime adapter. */
bool companion_s3_offline_voice_target_backend_accept_event(
    companion_s3_offline_voice_target_backend_t *backend,
    const companion_s3_esp_sr_voice_event_t *event, uint32_t request_id, uint32_t now_ms,
    uint32_t audio_duration_ms);

bool companion_s3_offline_voice_target_backend_take_semantic(
    companion_s3_offline_voice_target_backend_t *backend,
    companion_s3_offline_dialogue_semantic_t *semantic);

/* The U5 decision is retained for the offline task, which owns the potentially
 * blocking TTS handoff. This callback-facing path never plays audio directly. */
bool companion_s3_offline_voice_target_backend_publish_u5_decision(
    companion_s3_offline_voice_target_backend_t *backend, uint32_t request_id, bool accepted);

bool companion_s3_offline_voice_target_backend_take_u5_decision(
    const companion_s3_offline_voice_target_backend_t *backend,
    companion_s3_offline_voice_u5_decision_t *decision);

bool companion_s3_offline_voice_target_backend_complete_u5_decision(
    companion_s3_offline_voice_target_backend_t *backend, uint32_t request_id);

#endif
