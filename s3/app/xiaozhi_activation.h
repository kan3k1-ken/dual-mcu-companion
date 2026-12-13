#ifndef COMPANION_S3_XIAOZHI_ACTIVATION_H
#define COMPANION_S3_XIAOZHI_ACTIVATION_H

#include <stdbool.h>
#include <stddef.h>

#include "xiaozhi_websocket_session.h"

#define COMPANION_S3_XIAOZHI_ACTIVATION_CODE_MAX 6U
#define COMPANION_S3_XIAOZHI_ACTIVATION_CHALLENGE_MAX 256U
#define COMPANION_S3_XIAOZHI_ACTIVATION_MESSAGE_MAX 192U
#define COMPANION_S3_XIAOZHI_WEBSOCKET_URL_MAX 255U
#define COMPANION_S3_XIAOZHI_WEBSOCKET_TOKEN_MAX 255U

typedef struct {
    char code[COMPANION_S3_XIAOZHI_ACTIVATION_CODE_MAX + 1U];
    char challenge[COMPANION_S3_XIAOZHI_ACTIVATION_CHALLENGE_MAX + 1U];
    char message[COMPANION_S3_XIAOZHI_ACTIVATION_MESSAGE_MAX + 1U];
    char websocket_url[COMPANION_S3_XIAOZHI_WEBSOCKET_URL_MAX + 1U];
    char websocket_token[COMPANION_S3_XIAOZHI_WEBSOCKET_TOKEN_MAX + 1U];
    bool has_code;
    bool has_challenge;
    bool has_message;
    bool has_websocket_url;
    bool has_websocket_token;
} companion_s3_xiaozhi_activation_t;

/* Parses only the official OTA response's activation object. Unknown fields
 * are ignored; malformed or oversized values fail closed. */
bool companion_s3_xiaozhi_activation_parse_response(const char *json, size_t json_bytes,
                                                    companion_s3_xiaozhi_activation_t *activation);

/* The official console accepts a six-digit numeric device code. */
bool companion_s3_xiaozhi_activation_code_valid(const char *code);

/* Formats only the validated six-digit code for user-visible diagnostics. */
bool companion_s3_xiaozhi_activation_format_code(
    const companion_s3_xiaozhi_activation_t *activation, char *output, size_t output_capacity,
    size_t *output_bytes);

/* Converts a complete official WebSocket response into the existing session
 * contract. No storage or network operation is performed. */
bool companion_s3_xiaozhi_activation_to_session(const companion_s3_xiaozhi_activation_t *activation,
                                                const char *device_id, const char *client_id,
                                                uint32_t connect_timeout_ms,
                                                companion_s3_xiaozhi_session_config_t *session);

#endif
