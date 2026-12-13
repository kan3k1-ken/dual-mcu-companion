#ifndef COMPANION_S3_XIAOZHI_WEBSOCKET_SESSION_H
#define COMPANION_S3_XIAOZHI_WEBSOCKET_SESSION_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_S3_XIAOZHI_ENDPOINT_MAX 255U
#define COMPANION_S3_XIAOZHI_TOKEN_MAX 255U
#define COMPANION_S3_XIAOZHI_DEVICE_ID_MAX 32U
#define COMPANION_S3_XIAOZHI_CLIENT_ID_MAX 64U
#define COMPANION_S3_XIAOZHI_SERVER_SESSION_ID_MAX 96U
#define COMPANION_S3_XIAOZHI_TEXT_MAX 384U
#define COMPANION_S3_XIAOZHI_HELLO_MAX_BYTES 256U

typedef enum {
    COMPANION_S3_XIAOZHI_SESSION_UNAVAILABLE = 0,
    COMPANION_S3_XIAOZHI_SESSION_CONFIGURED,
    COMPANION_S3_XIAOZHI_SESSION_CONNECTING,
    COMPANION_S3_XIAOZHI_SESSION_READY,
    COMPANION_S3_XIAOZHI_SESSION_SPEAKING,
    COMPANION_S3_XIAOZHI_SESSION_FAULT
} companion_s3_xiaozhi_session_state_t;

typedef enum {
    COMPANION_S3_XIAOZHI_EVENT_HELLO = 0,
    COMPANION_S3_XIAOZHI_EVENT_STT,
    COMPANION_S3_XIAOZHI_EVENT_LLM,
    COMPANION_S3_XIAOZHI_EVENT_TTS,
    COMPANION_S3_XIAOZHI_EVENT_MCP,
    COMPANION_S3_XIAOZHI_EVENT_ERROR,
    COMPANION_S3_XIAOZHI_EVENT_COUNT
} companion_s3_xiaozhi_event_type_t;

typedef enum {
    COMPANION_S3_XIAOZHI_TTS_NONE = 0,
    COMPANION_S3_XIAOZHI_TTS_START,
    COMPANION_S3_XIAOZHI_TTS_STOP,
    COMPANION_S3_XIAOZHI_TTS_SENTENCE_START,
    COMPANION_S3_XIAOZHI_TTS_SENTENCE_END
} companion_s3_xiaozhi_tts_state_t;

typedef enum {
    COMPANION_S3_XIAOZHI_EMOTION_NONE = 0,
    COMPANION_S3_XIAOZHI_EMOTION_NEUTRAL,
    COMPANION_S3_XIAOZHI_EMOTION_HAPPY,
    COMPANION_S3_XIAOZHI_EMOTION_LAUGHING,
    COMPANION_S3_XIAOZHI_EMOTION_FUNNY,
    COMPANION_S3_XIAOZHI_EMOTION_SAD,
    COMPANION_S3_XIAOZHI_EMOTION_ANGRY,
    COMPANION_S3_XIAOZHI_EMOTION_CRYING,
    COMPANION_S3_XIAOZHI_EMOTION_LOVING,
    COMPANION_S3_XIAOZHI_EMOTION_EMBARRASSED,
    COMPANION_S3_XIAOZHI_EMOTION_SURPRISED,
    COMPANION_S3_XIAOZHI_EMOTION_SHOCKED,
    COMPANION_S3_XIAOZHI_EMOTION_THINKING,
    COMPANION_S3_XIAOZHI_EMOTION_WINKING,
    COMPANION_S3_XIAOZHI_EMOTION_COOL,
    COMPANION_S3_XIAOZHI_EMOTION_RELAXED,
    COMPANION_S3_XIAOZHI_EMOTION_DELICIOUS,
    COMPANION_S3_XIAOZHI_EMOTION_KISSY,
    COMPANION_S3_XIAOZHI_EMOTION_CONFIDENT,
    COMPANION_S3_XIAOZHI_EMOTION_SLEEPY,
    COMPANION_S3_XIAOZHI_EMOTION_SILLY,
    COMPANION_S3_XIAOZHI_EMOTION_CONFUSED,
    COMPANION_S3_XIAOZHI_EMOTION_COUNT
} companion_s3_xiaozhi_emotion_t;

typedef struct {
    const char *endpoint_url;
    const char *bearer_token;
    const char *device_id;
    const char *client_id;
    uint32_t connect_timeout_ms;
} companion_s3_xiaozhi_session_config_t;

typedef struct {
    companion_s3_xiaozhi_event_type_t type;
    companion_s3_xiaozhi_tts_state_t tts_state;
    companion_s3_xiaozhi_emotion_t emotion;
    const char *transport;
    const char *session_id;
    const char *text;
    uint16_t text_bytes;
    uint32_t sample_rate_hz;
    uint32_t frame_duration_ms;
} companion_s3_xiaozhi_server_event_t;

typedef struct {
    char endpoint_url[COMPANION_S3_XIAOZHI_ENDPOINT_MAX + 1U];
    char bearer_token[COMPANION_S3_XIAOZHI_TOKEN_MAX + 1U];
    char device_id[COMPANION_S3_XIAOZHI_DEVICE_ID_MAX + 1U];
    char client_id[COMPANION_S3_XIAOZHI_CLIENT_ID_MAX + 1U];
    char server_session_id[COMPANION_S3_XIAOZHI_SERVER_SESSION_ID_MAX + 1U];
    char last_text[COMPANION_S3_XIAOZHI_TEXT_MAX + 1U];
    uint32_t connect_timeout_ms;
    uint32_t connecting_since_ms;
    uint32_t last_incoming_ms;
    uint32_t server_sample_rate_hz;
    uint32_t server_frame_duration_ms;
    uint16_t last_text_bytes;
    companion_s3_xiaozhi_session_state_t state;
    bool hello_sent;
    bool action_authority;
} companion_s3_xiaozhi_session_t;

void companion_s3_xiaozhi_session_init(companion_s3_xiaozhi_session_t *session);
bool companion_s3_xiaozhi_session_configure(companion_s3_xiaozhi_session_t *session,
                                            const companion_s3_xiaozhi_session_config_t *config);
bool companion_s3_xiaozhi_session_begin_connect(companion_s3_xiaozhi_session_t *session,
                                                uint32_t now_ms);
bool companion_s3_xiaozhi_session_build_hello(const companion_s3_xiaozhi_session_t *session,
                                              char *output, size_t output_capacity);
bool companion_s3_xiaozhi_session_build_wake_detect(const companion_s3_xiaozhi_session_t *session,
                                                    const char *wake_word, bool wake_audio_sent,
                                                    char *output, size_t output_capacity);
bool companion_s3_xiaozhi_session_build_listen_start(const companion_s3_xiaozhi_session_t *session,
                                                     const char *mode, char *output,
                                                     size_t output_capacity);
bool companion_s3_xiaozhi_session_mark_hello_sent(companion_s3_xiaozhi_session_t *session);
bool companion_s3_xiaozhi_session_on_server_event(companion_s3_xiaozhi_session_t *session,
                                                  const companion_s3_xiaozhi_server_event_t *event);
void companion_s3_xiaozhi_session_on_disconnect(companion_s3_xiaozhi_session_t *session);
void companion_s3_xiaozhi_session_note_incoming(companion_s3_xiaozhi_session_t *session,
                                                uint32_t now_ms);
bool companion_s3_xiaozhi_session_timed_out(companion_s3_xiaozhi_session_t *session,
                                            uint32_t now_ms);

#endif
