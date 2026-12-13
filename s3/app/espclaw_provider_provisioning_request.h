#ifndef COMPANION_S3_ESPCLAW_PROVIDER_PROVISIONING_REQUEST_H
#define COMPANION_S3_ESPCLAW_PROVIDER_PROVISIONING_REQUEST_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_S3_ESPCLAW_PROVIDER_KEY_CAPACITY (320U)
#define COMPANION_S3_ESPCLAW_PROVIDER_HTTP_BODY_CAPACITY (4096U)
#define COMPANION_S3_ESPCLAW_PROVIDER_MAX_UPDATES (12U)

typedef enum {
    COMPANION_S3_ESPCLAW_CONFIG_LLM_API_KEY = 0,
    COMPANION_S3_ESPCLAW_CONFIG_LLM_BACKEND_TYPE,
    COMPANION_S3_ESPCLAW_CONFIG_LLM_MODEL,
    COMPANION_S3_ESPCLAW_CONFIG_LLM_BASE_URL,
    COMPANION_S3_ESPCLAW_CONFIG_LLM_AUTH_TYPE,
    COMPANION_S3_ESPCLAW_CONFIG_LLM_TIMEOUT_MS,
    COMPANION_S3_ESPCLAW_CONFIG_LLM_MAX_TOKENS,
    COMPANION_S3_ESPCLAW_CONFIG_LLM_DEFAULT_IMAGE_MAX_BYTES,
    COMPANION_S3_ESPCLAW_CONFIG_LLM_MAX_TOKENS_FIELD,
    COMPANION_S3_ESPCLAW_CONFIG_LLM_SUPPORTS_TOOLS,
    COMPANION_S3_ESPCLAW_CONFIG_LLM_SUPPORTS_VISION,
    COMPANION_S3_ESPCLAW_CONFIG_LLM_IMAGE_REMOTE_URL_ONLY,
    COMPANION_S3_ESPCLAW_CONFIG_QQ_APP_ID,
    COMPANION_S3_ESPCLAW_CONFIG_QQ_APP_SECRET,
    COMPANION_S3_ESPCLAW_CONFIG_QQ_MSG_TYPE,
    COMPANION_S3_ESPCLAW_CONFIG_FEISHU_APP_ID,
    COMPANION_S3_ESPCLAW_CONFIG_FEISHU_APP_SECRET,
    COMPANION_S3_ESPCLAW_CONFIG_TG_BOT_TOKEN,
    COMPANION_S3_ESPCLAW_CONFIG_WECHAT_TOKEN,
    COMPANION_S3_ESPCLAW_CONFIG_WECHAT_BASE_URL,
    COMPANION_S3_ESPCLAW_CONFIG_WECHAT_CDN_BASE_URL,
    COMPANION_S3_ESPCLAW_CONFIG_WECHAT_ACCOUNT_ID,
    COMPANION_S3_ESPCLAW_CONFIG_SEARCH_BRAVE_KEY,
    COMPANION_S3_ESPCLAW_CONFIG_SEARCH_TAVILY_KEY,
    COMPANION_S3_ESPCLAW_CONFIG_ENABLED_CAP_GROUPS,
    COMPANION_S3_ESPCLAW_CONFIG_LLM_VISIBLE_CAP_GROUPS,
    COMPANION_S3_ESPCLAW_CONFIG_ENABLED_LUA_MODULES,
    COMPANION_S3_ESPCLAW_CONFIG_FIELD_COUNT
} companion_s3_espclaw_config_field_t;

typedef struct {
    companion_s3_espclaw_config_field_t field;
    char value[COMPANION_S3_ESPCLAW_PROVIDER_KEY_CAPACITY];
} companion_s3_espclaw_provider_update_t;

typedef struct {
    companion_s3_espclaw_provider_update_t updates[COMPANION_S3_ESPCLAW_PROVIDER_MAX_UPDATES];
    size_t update_count;
} companion_s3_espclaw_provider_request_t;

typedef struct {
    bool llm_configured;
    bool qq_configured;
    bool feishu_configured;
    bool telegram_configured;
    bool wechat_configured;
    bool brave_configured;
    bool tavily_configured;
    bool restart_required;
} companion_s3_espclaw_provider_status_t;

bool companion_s3_espclaw_provider_request_is_valid(
    const companion_s3_espclaw_provider_request_t *request);
const char *
companion_s3_espclaw_provider_request_get(const companion_s3_espclaw_provider_request_t *request,
                                          companion_s3_espclaw_config_field_t field);

/* A provider slot is configured only when the official NVS string is
 * non-empty and terminates within the fixed app_claw capacity. */
bool companion_s3_espclaw_provider_value_is_configured(const char *value);

/* Accepts only pinned official app_config field names. The endpoint is a
 * bounded partial update; an empty string deliberately clears one field. */
bool companion_s3_espclaw_provider_http_parse_config(
    const uint8_t *body, size_t body_length, companion_s3_espclaw_provider_request_t *request);

#endif
