#ifndef COMPANION_S3_OFFLINE_DIALOGUE_H
#define COMPANION_S3_OFFLINE_DIALOGUE_H

#include <stdbool.h>
#include <stdint.h>

#include "companion_contracts.h"
#include "local_voice_provider.h"

#define COMPANION_S3_DIALOGUE_MAX_HISTORY 8U
#define COMPANION_S3_DIALOGUE_MAX_TRANSCRIPT_BYTES 512U
#define COMPANION_S3_DIALOGUE_MAX_TEXT_BYTES 384U
#define COMPANION_S3_DIALOGUE_MAX_DISPLAY_NAME_BYTES 48U
#define COMPANION_S3_DIALOGUE_SESSION_TTL_MS 60000U

typedef enum {
    COMPANION_S3_DIALOGUE_UNKNOWN = 0,
    COMPANION_S3_DIALOGUE_GREETING,
    COMPANION_S3_DIALOGUE_STATUS,
    COMPANION_S3_DIALOGUE_ENVIRONMENT,
    COMPANION_S3_DIALOGUE_COMFORT,
    COMPANION_S3_DIALOGUE_REPEAT,
    COMPANION_S3_DIALOGUE_EXPRESSION,
    COMPANION_S3_DIALOGUE_SAFE_ACTION,
    COMPANION_S3_DIALOGUE_COUNT
} companion_s3_dialogue_act_t;

typedef enum {
    COMPANION_S3_DIALOGUE_AFFECT_CALM = 0,
    COMPANION_S3_DIALOGUE_AFFECT_LISTENING,
    COMPANION_S3_DIALOGUE_AFFECT_POSITIVE,
    COMPANION_S3_DIALOGUE_AFFECT_CONCERNED,
    COMPANION_S3_DIALOGUE_AFFECT_PLAYFUL,
    COMPANION_S3_DIALOGUE_AFFECT_CAUTIOUS,
    COMPANION_S3_DIALOGUE_AFFECT_COUNT
} companion_s3_dialogue_affect_t;

typedef enum {
    COMPANION_S3_DIALOGUE_STYLE_NEUTRAL = 0,
    COMPANION_S3_DIALOGUE_STYLE_WARM,
    COMPANION_S3_DIALOGUE_STYLE_QUIET,
    COMPANION_S3_DIALOGUE_STYLE_GENTLE,
    COMPANION_S3_DIALOGUE_STYLE_COUNT
} companion_s3_dialogue_style_t;

typedef enum {
    COMPANION_S3_DIALOGUE_OK = 0,
    COMPANION_S3_DIALOGUE_INVALID_INPUT,
    COMPANION_S3_DIALOGUE_PRIVACY_REJECTED,
    COMPANION_S3_DIALOGUE_UTF8_REJECTED,
    COMPANION_S3_DIALOGUE_STATE_UNAVAILABLE,
    COMPANION_S3_DIALOGUE_SESSION_EXPIRED,
    COMPANION_S3_DIALOGUE_ACTION_REJECTED,
    COMPANION_S3_DIALOGUE_TEXT_OVERFLOW
} companion_s3_dialogue_reason_t;

typedef struct {
    uint32_t request_id;
    companion_s3_dialogue_act_t act;
    companion_intent_t requested_intent;
    uint16_t asr_confidence;
    companion_local_voice_privacy_state_t physical_privacy;
    companion_local_voice_privacy_state_t logical_privacy;
    uint32_t timestamp_ms;
    uint32_t audio_duration_ms;
    uint16_t transcript_bytes;
    char transcript[COMPANION_S3_DIALOGUE_MAX_TRANSCRIPT_BYTES + 1U];
} companion_s3_offline_dialogue_semantic_t;

typedef struct {
    bool valid;
    uint32_t timestamp_ms;
    uint32_t ttl_ms;
    companion_s3_dialogue_affect_t affect;
    companion_s3_dialogue_style_t style;
    bool environment_valid;
    int16_t temperature_deci_c;
    uint8_t humidity_percent;
    bool action_allowed;
    companion_intent_t action_intent;
    uint8_t display_name_bytes;
    char display_name[COMPANION_S3_DIALOGUE_MAX_DISPLAY_NAME_BYTES + 1U];
} companion_s3_offline_dialogue_projection_t;

typedef struct {
    bool active;
    uint32_t last_activity_ms;
    uint8_t history_count;
    char last_reply[COMPANION_S3_DIALOGUE_MAX_TEXT_BYTES + 1U];
    uint16_t last_reply_bytes;
} companion_s3_offline_dialogue_t;

typedef struct {
    bool accepted;
    companion_s3_dialogue_reason_t reason;
    companion_s3_dialogue_act_t act;
    companion_intent_t intent;
    bool requires_tts;
    uint16_t text_bytes;
    char text[COMPANION_S3_DIALOGUE_MAX_TEXT_BYTES + 1U];
} companion_s3_offline_dialogue_reply_t;

void companion_s3_offline_dialogue_init(companion_s3_offline_dialogue_t *dialogue);

/* Consumes one already-recognized local-ASR semantic result. This task-only,
 * non-blocking function performs no audio, TTS, UART, storage, allocation, or
 * network I/O. It emits only a bounded reply and abstract high-level intent. */
bool companion_s3_offline_dialogue_handle(
    companion_s3_offline_dialogue_t *dialogue,
    const companion_s3_offline_dialogue_semantic_t *semantic,
    const companion_s3_offline_dialogue_projection_t *projection, uint32_t now_ms,
    companion_s3_offline_dialogue_reply_t *reply);

#endif
