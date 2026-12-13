#ifndef COMPANION_S3_XIAOZHI_HTTP_REQUEST_H
#define COMPANION_S3_XIAOZHI_HTTP_REQUEST_H

#include "xiaozhi_websocket_session.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_S3_XIAOZHI_HTTP_BODY_CAPACITY (768U)

typedef struct {
    char endpoint_url[COMPANION_S3_XIAOZHI_ENDPOINT_MAX + 1U];
    char bearer_token[COMPANION_S3_XIAOZHI_TOKEN_MAX + 1U];
    char device_id[COMPANION_S3_XIAOZHI_DEVICE_ID_MAX + 1U];
    char client_id[COMPANION_S3_XIAOZHI_CLIENT_ID_MAX + 1U];
    uint32_t connect_timeout_ms;
} companion_s3_xiaozhi_http_config_request_t;

typedef enum {
    COMPANION_S3_XIAOZHI_HTTP_ACTION_START = 0,
    COMPANION_S3_XIAOZHI_HTTP_ACTION_STOP
} companion_s3_xiaozhi_http_action_t;

/* Parses one complete, bounded configuration object. It accepts no escaped or
 * unknown members, never logs or retains the input span, and writes output
 * only after all five unique members are valid. */
bool companion_s3_xiaozhi_http_parse_config(const uint8_t *body, size_t body_length,
                                            companion_s3_xiaozhi_http_config_request_t *request);

/* Parses exactly {"action":"start"} or {"action":"stop"}. */
bool companion_s3_xiaozhi_http_parse_action(const uint8_t *body, size_t body_length,
                                            companion_s3_xiaozhi_http_action_t *action);

bool companion_s3_xiaozhi_http_parse_revoke(const uint8_t *body, size_t body_length);

#endif
