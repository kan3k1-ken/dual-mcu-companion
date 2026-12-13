#ifndef COMPANION_S3_ONLINE_AI_HTTP_REQUEST_H
#define COMPANION_S3_ONLINE_AI_HTTP_REQUEST_H

#include "online_ai_credentials.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_S3_ONLINE_AI_HTTP_BODY_CAPACITY (4608U)

typedef struct {
    char endpoint_url[COMPANION_S3_ONLINE_AI_ENDPOINT_URL_MAX + 1U];
    char bearer_token[COMPANION_S3_ONLINE_AI_BEARER_TOKEN_MAX + 1U];
    char server_cert_pem[COMPANION_S3_ONLINE_AI_SERVER_CERT_MAX + 1U];
    uint32_t timeout_ms;
} companion_s3_online_ai_http_config_request_t;

typedef enum {
    COMPANION_S3_ONLINE_AI_HTTP_CONFIGURE = 0,
    COMPANION_S3_ONLINE_AI_HTTP_REVOKE
} companion_s3_online_ai_http_action_t;

bool companion_s3_online_ai_http_parse_config(
    const uint8_t *body, size_t body_length, companion_s3_online_ai_http_config_request_t *request);

/* The revoke form is exactly {"action":"revoke"}; no other members are accepted. */
bool companion_s3_online_ai_http_parse_revoke(const uint8_t *body, size_t body_length);

#endif
