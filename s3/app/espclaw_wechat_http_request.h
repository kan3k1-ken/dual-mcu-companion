#ifndef COMPANION_S3_ESPCLAW_WECHAT_HTTP_REQUEST_H
#define COMPANION_S3_ESPCLAW_WECHAT_HTTP_REQUEST_H

#include "espclaw_wechat_protocol.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_S3_ESPCLAW_WECHAT_HTTP_BASE_URL_CAPACITY (192U)
#define COMPANION_S3_ESPCLAW_WECHAT_HTTP_CERT_CAPACITY (4096U)
#define COMPANION_S3_ESPCLAW_WECHAT_HTTP_BODY_CAPACITY (8192U)
#define COMPANION_S3_ESPCLAW_WECHAT_HTTP_TIMEOUT_MS_MAX (120000U)

typedef struct {
    char base_url[COMPANION_S3_ESPCLAW_WECHAT_HTTP_BASE_URL_CAPACITY];
    char bot_token[COMPANION_S3_ESPCLAW_WECHAT_TOKEN_CAPACITY];
    char server_cert_pem[COMPANION_S3_ESPCLAW_WECHAT_HTTP_CERT_CAPACITY];
    uint32_t timeout_ms;
} companion_s3_espclaw_wechat_http_config_t;

bool companion_s3_espclaw_wechat_http_parse_config(
    const uint8_t *body, size_t body_length, companion_s3_espclaw_wechat_http_config_t *config);

#endif
