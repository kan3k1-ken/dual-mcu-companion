#include "xiaozhi_websocket_session.h"

#include <stdio.h>
#include <string.h>

#define COMPANION_S3_XIAOZHI_INCOMING_IDLE_TIMEOUT_MS (120000U)

static bool copy_required(char *destination, size_t capacity, const char *source) {
    size_t length = 0U;

    if (destination == NULL || source == NULL || capacity == 0U) {
        return false;
    }
    while (length < capacity && source[length] != '\0') {
        ++length;
    }
    if (length == 0U || length >= capacity) {
        return false;
    }
    (void)memcpy(destination, source, length);
    destination[length] = '\0';
    return true;
}

static bool valid_header_value(const char *value, size_t capacity) {
    size_t length = 0U;

    if (value == NULL || capacity == 0U) {
        return false;
    }
    while (length < capacity && value[length] != '\0') {
        const unsigned char character = (unsigned char)value[length];

        if (character < 0x20U || character == 0x7FU) {
            return false;
        }
        ++length;
    }
    return length > 0U && length < capacity;
}

static bool has_wss_authority(const char *endpoint_url) {
    char first_authority_character;

    if (strncmp(endpoint_url, "wss://", 6U) != 0) {
        return false;
    }
    first_authority_character = endpoint_url[6U];

    return first_authority_character != '\0' && first_authority_character != '/' &&
           first_authority_character != '?' && first_authority_character != '#';
}

static bool valid_listen_mode(const char *mode) {
    return mode != NULL && (strcmp(mode, "auto") == 0 || strcmp(mode, "manual") == 0 ||
                            strcmp(mode, "realtime") == 0);
}

static bool copy_optional_text(companion_s3_xiaozhi_session_t *session,
                               const companion_s3_xiaozhi_server_event_t *event) {
    if (event->text == NULL || event->text_bytes == 0U ||
        event->text_bytes > COMPANION_S3_XIAOZHI_TEXT_MAX ||
        event->text[event->text_bytes] != '\0') {
        return false;
    }
    (void)memcpy(session->last_text, event->text, event->text_bytes + 1U);
    session->last_text_bytes = event->text_bytes;
    return true;
}

void companion_s3_xiaozhi_session_init(companion_s3_xiaozhi_session_t *session) {
    if (session != NULL) {
        *session = (companion_s3_xiaozhi_session_t){0};
    }
}

bool companion_s3_xiaozhi_session_configure(companion_s3_xiaozhi_session_t *session,
                                            const companion_s3_xiaozhi_session_config_t *config) {
    companion_s3_xiaozhi_session_t replacement;

    if (session == NULL || config == NULL || config->endpoint_url == NULL ||
        !has_wss_authority(config->endpoint_url) || config->connect_timeout_ms == 0U ||
        !valid_header_value(config->bearer_token, COMPANION_S3_XIAOZHI_TOKEN_MAX + 1U) ||
        !valid_header_value(config->device_id, COMPANION_S3_XIAOZHI_DEVICE_ID_MAX + 1U) ||
        !valid_header_value(config->client_id, COMPANION_S3_XIAOZHI_CLIENT_ID_MAX + 1U)) {
        return false;
    }
    replacement = *session;
    if (!copy_required(replacement.endpoint_url, sizeof(replacement.endpoint_url),
                       config->endpoint_url) ||
        !copy_required(replacement.bearer_token, sizeof(replacement.bearer_token),
                       config->bearer_token) ||
        !copy_required(replacement.device_id, sizeof(replacement.device_id), config->device_id) ||
        !copy_required(replacement.client_id, sizeof(replacement.client_id), config->client_id)) {
        return false;
    }
    replacement.connect_timeout_ms = config->connect_timeout_ms;
    replacement.server_sample_rate_hz = 16000U;
    replacement.server_frame_duration_ms = 60U;
    replacement.server_session_id[0] = '\0';
    replacement.last_text[0] = '\0';
    replacement.last_text_bytes = 0U;
    replacement.hello_sent = false;
    replacement.action_authority = false;
    replacement.state = COMPANION_S3_XIAOZHI_SESSION_CONFIGURED;
    *session = replacement;
    return true;
}

bool companion_s3_xiaozhi_session_begin_connect(companion_s3_xiaozhi_session_t *session,
                                                uint32_t now_ms) {
    if (session == NULL || session->state != COMPANION_S3_XIAOZHI_SESSION_CONFIGURED) {
        return false;
    }
    session->connecting_since_ms = now_ms;
    session->hello_sent = false;
    session->state = COMPANION_S3_XIAOZHI_SESSION_CONNECTING;
    return true;
}

bool companion_s3_xiaozhi_session_build_hello(const companion_s3_xiaozhi_session_t *session,
                                              char *output, size_t output_capacity) {
    const int written =
        session == NULL || output == NULL ||
                session->state != COMPANION_S3_XIAOZHI_SESSION_CONNECTING
            ? -1
            : snprintf(output, output_capacity,
                       "{\"type\":\"hello\",\"version\":1,\"features\":{\"mcp\":true},"
                       "\"transport\":\"websocket\",\"audio_params\":{\"format\":\"opus\",\"sample_"
                       "rate\":16000,\"channels\":1,\"frame_duration\":60}}");
    return written > 0 && (size_t)written < output_capacity;
}

bool companion_s3_xiaozhi_session_mark_hello_sent(companion_s3_xiaozhi_session_t *session) {
    if (session == NULL || session->state != COMPANION_S3_XIAOZHI_SESSION_CONNECTING ||
        session->hello_sent) {
        return false;
    }
    session->hello_sent = true;
    return true;
}

bool companion_s3_xiaozhi_session_build_wake_detect(const companion_s3_xiaozhi_session_t *session,
                                                    const char *wake_word, bool wake_audio_sent,
                                                    char *output, size_t output_capacity) {
    const int written = session == NULL || wake_word == NULL || wake_word[0] == '\0' ||
                                !wake_audio_sent || output == NULL || output_capacity == 0U ||
                                (session->state != COMPANION_S3_XIAOZHI_SESSION_READY &&
                                 session->state != COMPANION_S3_XIAOZHI_SESSION_SPEAKING)
                            ? -1
                            : snprintf(output, output_capacity,
                                       "{\"session_id\":\"%s\",\"type\":\"listen\","
                                       "\"state\":\"detect\",\"text\":\"%s\"}",
                                       session->server_session_id, wake_word);
    return written > 0 && (size_t)written < output_capacity;
}

bool companion_s3_xiaozhi_session_build_listen_start(const companion_s3_xiaozhi_session_t *session,
                                                     const char *mode, char *output,
                                                     size_t output_capacity) {
    const int written = session == NULL || !valid_listen_mode(mode) || output == NULL ||
                                output_capacity == 0U ||
                                session->state != COMPANION_S3_XIAOZHI_SESSION_READY
                            ? -1
                            : snprintf(output, output_capacity,
                                       "{\"session_id\":\"%s\",\"type\":\"listen\","
                                       "\"state\":\"start\",\"mode\":\"%s\"}",
                                       session->server_session_id, mode);
    return written > 0 && (size_t)written < output_capacity;
}

bool companion_s3_xiaozhi_session_on_server_event(
    companion_s3_xiaozhi_session_t *session, const companion_s3_xiaozhi_server_event_t *event) {
    if (session == NULL || event == NULL || event->type >= COMPANION_S3_XIAOZHI_EVENT_COUNT) {
        return false;
    }
    if (event->type == COMPANION_S3_XIAOZHI_EVENT_HELLO) {
        const bool initial_handshake = session->state == COMPANION_S3_XIAOZHI_SESSION_CONNECTING;

        /* The official protocol parser accepts a valid server hello whenever
         * it is received.  Require the client hello only for the initial
         * handshake, while treating later hellos as idempotent negotiation
         * updates instead of a transport fault. */
        if ((initial_handshake && !session->hello_sent) ||
            (!initial_handshake && session->state != COMPANION_S3_XIAOZHI_SESSION_READY &&
             session->state != COMPANION_S3_XIAOZHI_SESSION_SPEAKING) ||
            event->transport == NULL || strcmp(event->transport, "websocket") != 0) {
            return false;
        }
        if (event->session_id != NULL && event->session_id[0] != '\0' &&
            !copy_required(session->server_session_id, sizeof(session->server_session_id),
                           event->session_id)) {
            return false;
        }
        if ((event->sample_rate_hz != 0U &&
             (event->sample_rate_hz < 8000U || event->sample_rate_hz > 48000U)) ||
            (event->frame_duration_ms != 0U && event->frame_duration_ms != 20U &&
             event->frame_duration_ms != 40U && event->frame_duration_ms != 60U)) {
            return false;
        }
        if (event->sample_rate_hz != 0U) {
            session->server_sample_rate_hz = event->sample_rate_hz;
        }
        if (event->frame_duration_ms != 0U) {
            session->server_frame_duration_ms = event->frame_duration_ms;
        }
        if (initial_handshake) {
            session->state = COMPANION_S3_XIAOZHI_SESSION_READY;
        }
        return true;
    }
    if (event->type == COMPANION_S3_XIAOZHI_EVENT_MCP) {
        /* Official MCP initialization may precede the server hello. It is a
         * transport control envelope, never action authority. */
        return (session->state == COMPANION_S3_XIAOZHI_SESSION_CONNECTING && session->hello_sent) ||
               session->state == COMPANION_S3_XIAOZHI_SESSION_READY ||
               session->state == COMPANION_S3_XIAOZHI_SESSION_SPEAKING;
    }
    if (event->type == COMPANION_S3_XIAOZHI_EVENT_ERROR) {
        /* Server errors are protocol diagnostics, not a hello or an action.
         * Preserve the current authenticated turn so the transport owner can
         * decide whether the peer closed the connection. */
        return (session->state == COMPANION_S3_XIAOZHI_SESSION_CONNECTING && session->hello_sent) ||
               session->state == COMPANION_S3_XIAOZHI_SESSION_READY ||
               session->state == COMPANION_S3_XIAOZHI_SESSION_SPEAKING;
    }
    if (session->state != COMPANION_S3_XIAOZHI_SESSION_READY &&
        session->state != COMPANION_S3_XIAOZHI_SESSION_SPEAKING) {
        return false;
    }
    if (event->type == COMPANION_S3_XIAOZHI_EVENT_TTS) {
        if (event->tts_state == COMPANION_S3_XIAOZHI_TTS_STOP) {
            if (event->text != NULL || event->text_bytes != 0U) {
                return false;
            }
            session->state = COMPANION_S3_XIAOZHI_SESSION_READY;
            return true;
        }
        if (event->tts_state == COMPANION_S3_XIAOZHI_TTS_SENTENCE_END) {
            session->state = COMPANION_S3_XIAOZHI_SESSION_SPEAKING;
            return true;
        }
        if (event->tts_state != COMPANION_S3_XIAOZHI_TTS_START &&
            event->tts_state != COMPANION_S3_XIAOZHI_TTS_SENTENCE_START) {
            return false;
        }
        if (event->text == NULL && event->text_bytes == 0U) {
            session->last_text[0] = '\0';
            session->last_text_bytes = 0U;
        } else if (!copy_optional_text(session, event)) {
            return false;
        }
        session->state = COMPANION_S3_XIAOZHI_SESSION_SPEAKING;
        return true;
    }
    /* Official Xiaozhi LLM events can carry only an emotion. Unlike STT,
     * an absent transcript is a valid non-actuating state update. */
    if (event->type == COMPANION_S3_XIAOZHI_EVENT_LLM &&
        (event->text == NULL || event->text_bytes == 0U)) {
        return true;
    }
    return copy_optional_text(session, event);
}

void companion_s3_xiaozhi_session_on_disconnect(companion_s3_xiaozhi_session_t *session) {
    if (session != NULL && session->state != COMPANION_S3_XIAOZHI_SESSION_UNAVAILABLE) {
        session->hello_sent = false;
        session->server_session_id[0] = '\0';
        session->state = COMPANION_S3_XIAOZHI_SESSION_CONFIGURED;
    }
}

void companion_s3_xiaozhi_session_note_incoming(companion_s3_xiaozhi_session_t *session,
                                                uint32_t now_ms) {
    if (session != NULL && now_ms != 0U) {
        session->last_incoming_ms = now_ms;
    }
}

bool companion_s3_xiaozhi_session_timed_out(companion_s3_xiaozhi_session_t *session,
                                            uint32_t now_ms) {
    if (session == NULL || now_ms == 0U) {
        return false;
    }
    if (session->state == COMPANION_S3_XIAOZHI_SESSION_CONNECTING &&
        (uint32_t)(now_ms - session->connecting_since_ms) >= session->connect_timeout_ms) {
        session->state = COMPANION_S3_XIAOZHI_SESSION_FAULT;
        return true;
    }
    if ((session->state == COMPANION_S3_XIAOZHI_SESSION_READY ||
         session->state == COMPANION_S3_XIAOZHI_SESSION_SPEAKING) &&
        session->last_incoming_ms != 0U &&
        (uint32_t)(now_ms - session->last_incoming_ms) >=
            COMPANION_S3_XIAOZHI_INCOMING_IDLE_TIMEOUT_MS) {
        session->state = COMPANION_S3_XIAOZHI_SESSION_FAULT;
        return true;
    }
    return false;
}
