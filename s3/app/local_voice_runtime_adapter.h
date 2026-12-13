#ifndef COMPANION_S3_LOCAL_VOICE_RUNTIME_ADAPTER_H
#define COMPANION_S3_LOCAL_VOICE_RUNTIME_ADAPTER_H

#include "local_voice_provider.h"
#include "offline_dialogue.h"
#include "resource_scheduler.h"

#include <stdbool.h>

typedef enum {
    COMPANION_S3_LOCAL_VOICE_RUNTIME_IDLE = 0,
    COMPANION_S3_LOCAL_VOICE_RUNTIME_ACTIVE,
    COMPANION_S3_LOCAL_VOICE_RUNTIME_FAULT
} companion_s3_local_voice_runtime_state_t;

typedef enum {
    COMPANION_S3_LOCAL_VOICE_RUNTIME_OK = 0,
    COMPANION_S3_LOCAL_VOICE_RUNTIME_INVALID_INPUT,
    COMPANION_S3_LOCAL_VOICE_RUNTIME_ADMISSION_REJECTED,
    COMPANION_S3_LOCAL_VOICE_RUNTIME_RESOURCE_BUSY,
    COMPANION_S3_LOCAL_VOICE_RUNTIME_INVALID_STATE,
    COMPANION_S3_LOCAL_VOICE_RUNTIME_CONTEXT_UNAVAILABLE,
    COMPANION_S3_LOCAL_VOICE_RUNTIME_DIALOGUE_REJECTED,
    COMPANION_S3_LOCAL_VOICE_RUNTIME_TTS_REJECTED,
    COMPANION_S3_LOCAL_VOICE_RUNTIME_STOP_REJECTED
} companion_s3_local_voice_runtime_reason_t;

typedef bool (*companion_s3_dialogue_context_query_fn)(
    void *context, companion_s3_offline_dialogue_projection_t *projection);
typedef bool (*companion_s3_dialogue_tts_submit_fn)(
    void *context, const companion_s3_offline_dialogue_reply_t *reply);

typedef struct {
    void *context;
    companion_s3_dialogue_context_query_fn query_context;
    companion_s3_dialogue_tts_submit_fn submit_tts;
} companion_s3_offline_dialogue_callbacks_t;

typedef struct {
    companion_s3_local_voice_runtime_state_t state;
    companion_local_voice_reservation_t reservation;
    companion_s3_offline_dialogue_t dialogue;
    companion_s3_local_voice_runtime_reason_t last_reason;
} companion_s3_local_voice_runtime_adapter_t;

typedef struct {
    bool accepted;
    companion_s3_local_voice_runtime_reason_t reason;
    companion_local_voice_result_t admission;
} companion_s3_local_voice_runtime_result_t;

bool companion_s3_local_voice_runtime_adapter_init(
    companion_s3_local_voice_runtime_adapter_t *adapter);

companion_s3_local_voice_runtime_result_t companion_s3_local_voice_runtime_adapter_start(
    companion_s3_local_voice_runtime_adapter_t *adapter, companion_s3_scheduler_state_t *scheduler,
    companion_local_voice_provider_t *provider, const companion_local_voice_request_t *request);

bool companion_s3_local_voice_runtime_adapter_stop(
    companion_s3_local_voice_runtime_adapter_t *adapter, companion_s3_scheduler_state_t *scheduler,
    companion_local_voice_provider_t *provider);

/* Executes one pre-admitted local voice turn. Context and TTS callbacks are
 * supplied by the owning target runtime; this function performs neither I/O
 * nor direct hardware access. It always attempts to release the voice session
 * after a rejected context, dialogue, or TTS handoff. A successful TTS callback
 * is the caller's synchronous completion acknowledgement. */
bool companion_s3_local_voice_runtime_adapter_handle_dialogue(
    companion_s3_local_voice_runtime_adapter_t *adapter, companion_s3_scheduler_state_t *scheduler,
    companion_local_voice_provider_t *provider,
    const companion_s3_offline_dialogue_semantic_t *semantic,
    const companion_s3_offline_dialogue_callbacks_t *callbacks, uint32_t now_ms,
    companion_s3_offline_dialogue_reply_t *reply);

#endif
