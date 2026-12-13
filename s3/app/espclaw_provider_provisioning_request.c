#include "espclaw_provider_provisioning_request.h"

#include <string.h>

#include "cJSON.h"

typedef struct {
    companion_s3_espclaw_config_field_t field;
    const char *name;
    size_t capacity;
} field_definition_t;

static const field_definition_t FIELD_DEFINITIONS[] = {
    {COMPANION_S3_ESPCLAW_CONFIG_LLM_API_KEY, "llm_api_key", 320U},
    {COMPANION_S3_ESPCLAW_CONFIG_LLM_BACKEND_TYPE, "llm_backend_type", 32U},
    {COMPANION_S3_ESPCLAW_CONFIG_LLM_MODEL, "llm_model", 64U},
    {COMPANION_S3_ESPCLAW_CONFIG_LLM_BASE_URL, "llm_base_url", 320U},
    {COMPANION_S3_ESPCLAW_CONFIG_LLM_AUTH_TYPE, "llm_auth_type", 32U},
    {COMPANION_S3_ESPCLAW_CONFIG_LLM_TIMEOUT_MS, "llm_timeout_ms", 16U},
    {COMPANION_S3_ESPCLAW_CONFIG_LLM_MAX_TOKENS, "llm_max_tokens", 16U},
    {COMPANION_S3_ESPCLAW_CONFIG_LLM_DEFAULT_IMAGE_MAX_BYTES, "llm_default_image_max_bytes", 16U},
    {COMPANION_S3_ESPCLAW_CONFIG_LLM_MAX_TOKENS_FIELD, "llm_max_tokens_field", 32U},
    {COMPANION_S3_ESPCLAW_CONFIG_LLM_SUPPORTS_TOOLS, "llm_supports_tools", 8U},
    {COMPANION_S3_ESPCLAW_CONFIG_LLM_SUPPORTS_VISION, "llm_supports_vision", 8U},
    {COMPANION_S3_ESPCLAW_CONFIG_LLM_IMAGE_REMOTE_URL_ONLY, "llm_image_remote_url_only", 8U},
    {COMPANION_S3_ESPCLAW_CONFIG_QQ_APP_ID, "qq_app_id", 32U},
    {COMPANION_S3_ESPCLAW_CONFIG_QQ_APP_SECRET, "qq_app_secret", 320U},
    {COMPANION_S3_ESPCLAW_CONFIG_QQ_MSG_TYPE, "qq_msg_type", 8U},
    {COMPANION_S3_ESPCLAW_CONFIG_FEISHU_APP_ID, "feishu_app_id", 64U},
    {COMPANION_S3_ESPCLAW_CONFIG_FEISHU_APP_SECRET, "feishu_app_secret", 320U},
    {COMPANION_S3_ESPCLAW_CONFIG_TG_BOT_TOKEN, "tg_bot_token", 320U},
    {COMPANION_S3_ESPCLAW_CONFIG_WECHAT_TOKEN, "wechat_token", 320U},
    {COMPANION_S3_ESPCLAW_CONFIG_WECHAT_BASE_URL, "wechat_base_url", 320U},
    {COMPANION_S3_ESPCLAW_CONFIG_WECHAT_CDN_BASE_URL, "wechat_cdn_base_url", 320U},
    {COMPANION_S3_ESPCLAW_CONFIG_WECHAT_ACCOUNT_ID, "wechat_account_id", 32U},
    {COMPANION_S3_ESPCLAW_CONFIG_SEARCH_BRAVE_KEY, "search_brave_key", 320U},
    {COMPANION_S3_ESPCLAW_CONFIG_SEARCH_TAVILY_KEY, "search_tavily_key", 320U},
    {COMPANION_S3_ESPCLAW_CONFIG_ENABLED_CAP_GROUPS, "enabled_cap_groups", 320U},
    {COMPANION_S3_ESPCLAW_CONFIG_LLM_VISIBLE_CAP_GROUPS, "llm_visible_cap_groups", 320U},
    {COMPANION_S3_ESPCLAW_CONFIG_ENABLED_LUA_MODULES, "enabled_lua_modules", 320U},
};

static void secure_clear(void *buffer, size_t bytes) {
    volatile uint8_t *target = buffer;

    if (target == NULL) {
        return;
    }
    for (size_t index = 0U; index < bytes; ++index) {
        target[index] = 0U;
    }
}

static const field_definition_t *find_definition_by_name(const char *name) {
    if (name == NULL) {
        return NULL;
    }
    for (size_t index = 0U; index < sizeof(FIELD_DEFINITIONS) / sizeof(FIELD_DEFINITIONS[0]);
         ++index) {
        if (strcmp(FIELD_DEFINITIONS[index].name, name) == 0) {
            return &FIELD_DEFINITIONS[index];
        }
    }
    return NULL;
}

static const field_definition_t *
find_definition_by_field(companion_s3_espclaw_config_field_t field) {
    for (size_t index = 0U; index < sizeof(FIELD_DEFINITIONS) / sizeof(FIELD_DEFINITIONS[0]);
         ++index) {
        if (FIELD_DEFINITIONS[index].field == field) {
            return &FIELD_DEFINITIONS[index];
        }
    }
    return NULL;
}

bool companion_s3_espclaw_provider_value_is_configured(const char *value) {
    return value != NULL && value[0] != '\0' &&
           strnlen(value, COMPANION_S3_ESPCLAW_PROVIDER_KEY_CAPACITY) <
               COMPANION_S3_ESPCLAW_PROVIDER_KEY_CAPACITY;
}

const char *
companion_s3_espclaw_provider_request_get(const companion_s3_espclaw_provider_request_t *request,
                                          companion_s3_espclaw_config_field_t field) {
    if (request == NULL) {
        return NULL;
    }
    for (size_t index = 0U; index < request->update_count; ++index) {
        if (request->updates[index].field == field) {
            return request->updates[index].value;
        }
    }
    return NULL;
}

bool companion_s3_espclaw_provider_request_is_valid(
    const companion_s3_espclaw_provider_request_t *request) {
    uint64_t seen = 0U;

    if (request == NULL || request->update_count == 0U ||
        request->update_count > COMPANION_S3_ESPCLAW_PROVIDER_MAX_UPDATES) {
        return false;
    }
    for (size_t index = 0U; index < request->update_count; ++index) {
        const companion_s3_espclaw_provider_update_t *update = &request->updates[index];
        const field_definition_t *definition = find_definition_by_field(update->field);
        const uint64_t bit = update->field < 64 ? UINT64_C(1) << update->field : 0U;

        if (definition == NULL || bit == 0U || (seen & bit) != 0U ||
            strnlen(update->value, definition->capacity) >= definition->capacity) {
            return false;
        }
        seen |= bit;
    }
    return true;
}

static bool trailing_bytes_are_whitespace(const char *cursor, const uint8_t *end) {
    const uint8_t *current = (const uint8_t *)cursor;

    while (current != NULL && current < end) {
        if (*current != (uint8_t)' ' && *current != (uint8_t)'\t' && *current != (uint8_t)'\r' &&
            *current != (uint8_t)'\n') {
            return false;
        }
        ++current;
    }
    return current != NULL;
}

bool companion_s3_espclaw_provider_http_parse_config(
    const uint8_t *body, size_t body_length, companion_s3_espclaw_provider_request_t *request) {
    companion_s3_espclaw_provider_request_t candidate = {0};
    const char *parse_end = NULL;
    cJSON *root = NULL;
    cJSON *item = NULL;
    bool parsed = false;

    if (body == NULL || request == NULL || body_length == 0U ||
        body_length > COMPANION_S3_ESPCLAW_PROVIDER_HTTP_BODY_CAPACITY) {
        goto finished;
    }
    root = cJSON_ParseWithLengthOpts((const char *)body, body_length, &parse_end, false);
    if (!cJSON_IsObject(root) || !trailing_bytes_are_whitespace(parse_end, body + body_length)) {
        goto finished;
    }
    cJSON_ArrayForEach(item, root) {
        const field_definition_t *definition;
        companion_s3_espclaw_provider_update_t *update;
        size_t value_length;

        if (candidate.update_count >= COMPANION_S3_ESPCLAW_PROVIDER_MAX_UPDATES ||
            item->string == NULL || !cJSON_IsString(item) || item->valuestring == NULL) {
            goto finished;
        }
        definition = find_definition_by_name(item->string);
        if (definition == NULL) {
            goto finished;
        }
        value_length = strlen(item->valuestring);
        if (value_length >= definition->capacity) {
            goto finished;
        }
        update = &candidate.updates[candidate.update_count++];
        update->field = definition->field;
        (void)memcpy(update->value, item->valuestring, value_length + 1U);
    }
    if (!companion_s3_espclaw_provider_request_is_valid(&candidate)) {
        goto finished;
    }
    *request = candidate;
    parsed = true;

finished:
    cJSON_Delete(root);
    secure_clear(&candidate, sizeof(candidate));
    return parsed;
}
