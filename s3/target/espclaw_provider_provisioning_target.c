#include "espclaw_provider_provisioning_target.h"

#include <string.h>

#include "app_config.h"
#include "esp_heap_caps.h"
#include "sdkconfig.h"

#define COMPANION_S3_ESPCLAW_SEARCH_HTTP_ALLOWLIST "api.search.brave.com,api.tavily.com"

#if defined(CONFIG_NVS_ENCRYPTION) && CONFIG_NVS_ENCRYPTION
static void secure_clear(void *buffer, size_t bytes) {
    volatile uint8_t *target = buffer;

    if (target == NULL) {
        return;
    }
    for (size_t index = 0U; index < bytes; ++index) {
        target[index] = 0U;
    }
}

static app_config_t *allocate_config(void) {
    return heap_caps_calloc(1U, sizeof(app_config_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
}

static void free_config(app_config_t *config) {
    if (config != NULL) {
        secure_clear(config, sizeof(*config));
        heap_caps_free(config);
    }
}

static bool present(const char *value) {
    return companion_s3_espclaw_provider_value_is_configured(value);
}

static void fill_status(const app_config_t *config,
                        companion_s3_espclaw_provider_status_t *status) {
    const bool llm_auth_none = strcmp(config->llm_auth_type, "none") == 0;

    *status = (companion_s3_espclaw_provider_status_t){
        .llm_configured = present(config->llm_backend_type) && present(config->llm_model) &&
                          present(config->llm_base_url) &&
                          (llm_auth_none || present(config->llm_api_key)),
        .qq_configured = present(config->qq_app_id) && present(config->qq_app_secret),
        .feishu_configured = present(config->feishu_app_id) && present(config->feishu_app_secret),
        .telegram_configured = present(config->tg_bot_token),
        .wechat_configured = present(config->wechat_token) && present(config->wechat_base_url),
        .brave_configured = present(config->search_brave_key),
        .tavily_configured = present(config->search_tavily_key),
    };
}

static bool load_config(app_config_t *config) {
    return config != NULL && app_config_init() == ESP_OK && app_config_load(config) == ESP_OK;
}

static bool select_destination(app_config_t *config, companion_s3_espclaw_config_field_t field,
                               char **destination, size_t *capacity) {
#define SELECT(member)                                                                             \
    do {                                                                                           \
        *destination = config->member;                                                             \
        *capacity = sizeof(config->member);                                                        \
        return true;                                                                               \
    } while (0)
    switch (field) {
    case COMPANION_S3_ESPCLAW_CONFIG_LLM_API_KEY:
        SELECT(llm_api_key);
    case COMPANION_S3_ESPCLAW_CONFIG_LLM_BACKEND_TYPE:
        SELECT(llm_backend_type);
    case COMPANION_S3_ESPCLAW_CONFIG_LLM_MODEL:
        SELECT(llm_model);
    case COMPANION_S3_ESPCLAW_CONFIG_LLM_BASE_URL:
        SELECT(llm_base_url);
    case COMPANION_S3_ESPCLAW_CONFIG_LLM_AUTH_TYPE:
        SELECT(llm_auth_type);
    case COMPANION_S3_ESPCLAW_CONFIG_LLM_TIMEOUT_MS:
        SELECT(llm_timeout_ms);
    case COMPANION_S3_ESPCLAW_CONFIG_LLM_MAX_TOKENS:
        SELECT(llm_max_tokens);
    case COMPANION_S3_ESPCLAW_CONFIG_LLM_DEFAULT_IMAGE_MAX_BYTES:
        SELECT(llm_default_image_max_bytes);
    case COMPANION_S3_ESPCLAW_CONFIG_LLM_MAX_TOKENS_FIELD:
        SELECT(llm_max_tokens_field);
    case COMPANION_S3_ESPCLAW_CONFIG_LLM_SUPPORTS_TOOLS:
        SELECT(llm_supports_tools);
    case COMPANION_S3_ESPCLAW_CONFIG_LLM_SUPPORTS_VISION:
        SELECT(llm_supports_vision);
    case COMPANION_S3_ESPCLAW_CONFIG_LLM_IMAGE_REMOTE_URL_ONLY:
        SELECT(llm_image_remote_url_only);
    case COMPANION_S3_ESPCLAW_CONFIG_QQ_APP_ID:
        SELECT(qq_app_id);
    case COMPANION_S3_ESPCLAW_CONFIG_QQ_APP_SECRET:
        SELECT(qq_app_secret);
    case COMPANION_S3_ESPCLAW_CONFIG_QQ_MSG_TYPE:
        SELECT(qq_msg_type);
    case COMPANION_S3_ESPCLAW_CONFIG_FEISHU_APP_ID:
        SELECT(feishu_app_id);
    case COMPANION_S3_ESPCLAW_CONFIG_FEISHU_APP_SECRET:
        SELECT(feishu_app_secret);
    case COMPANION_S3_ESPCLAW_CONFIG_TG_BOT_TOKEN:
        SELECT(tg_bot_token);
    case COMPANION_S3_ESPCLAW_CONFIG_WECHAT_TOKEN:
        SELECT(wechat_token);
    case COMPANION_S3_ESPCLAW_CONFIG_WECHAT_BASE_URL:
        SELECT(wechat_base_url);
    case COMPANION_S3_ESPCLAW_CONFIG_WECHAT_CDN_BASE_URL:
        SELECT(wechat_cdn_base_url);
    case COMPANION_S3_ESPCLAW_CONFIG_WECHAT_ACCOUNT_ID:
        SELECT(wechat_account_id);
    case COMPANION_S3_ESPCLAW_CONFIG_SEARCH_BRAVE_KEY:
        SELECT(search_brave_key);
    case COMPANION_S3_ESPCLAW_CONFIG_SEARCH_TAVILY_KEY:
        SELECT(search_tavily_key);
    case COMPANION_S3_ESPCLAW_CONFIG_ENABLED_CAP_GROUPS:
        SELECT(enabled_cap_groups);
    case COMPANION_S3_ESPCLAW_CONFIG_LLM_VISIBLE_CAP_GROUPS:
        SELECT(llm_visible_cap_groups);
    case COMPANION_S3_ESPCLAW_CONFIG_ENABLED_LUA_MODULES:
        SELECT(enabled_lua_modules);
    default:
        return false;
    }
#undef SELECT
}

static bool apply_request(app_config_t *config,
                          const companion_s3_espclaw_provider_request_t *request) {
    if (!companion_s3_espclaw_provider_request_is_valid(request)) {
        return false;
    }
    for (size_t index = 0U; index < request->update_count; ++index) {
        char *destination = NULL;
        size_t capacity = 0U;

        if (!select_destination(config, request->updates[index].field, &destination, &capacity) ||
            strlcpy(destination, request->updates[index].value, capacity) >= capacity) {
            return false;
        }
    }
    (void)strlcpy(config->search_http_allowlist, COMPANION_S3_ESPCLAW_SEARCH_HTTP_ALLOWLIST,
                  sizeof(config->search_http_allowlist));
    return true;
}

bool companion_s3_espclaw_provider_provisioning_target_init(
    companion_s3_espclaw_provider_status_t *status) {
    app_config_t *config;
    bool loaded;

    if (status == NULL) {
        return false;
    }
    config = allocate_config();
    loaded = load_config(config);
    if (loaded) {
        fill_status(config, status);
    }
    free_config(config);
    return loaded;
}

bool companion_s3_espclaw_provider_provisioning_target_store(
    void *context, const companion_s3_espclaw_provider_request_t *request,
    companion_s3_espclaw_provider_status_t *status) {
    app_config_t *config;
    bool stored;

    (void)context;
    if (status == NULL) {
        return false;
    }
    config = allocate_config();
    stored =
        load_config(config) && apply_request(config, request) && app_config_save(config) == ESP_OK;
    if (stored) {
        fill_status(config, status);
    }
    free_config(config);
    return stored;
}

bool companion_s3_espclaw_provider_provisioning_target_clear(
    void *context, companion_s3_espclaw_provider_status_t *status) {
    app_config_t *config;
    bool cleared;

    (void)context;
    if (status == NULL) {
        return false;
    }
    config = allocate_config();
    cleared = load_config(config);
    if (cleared) {
        config->llm_api_key[0] = '\0';
        config->llm_backend_type[0] = '\0';
        config->llm_model[0] = '\0';
        config->llm_base_url[0] = '\0';
        config->llm_auth_type[0] = '\0';
        config->qq_app_id[0] = '\0';
        config->qq_app_secret[0] = '\0';
        config->feishu_app_id[0] = '\0';
        config->feishu_app_secret[0] = '\0';
        config->tg_bot_token[0] = '\0';
        config->wechat_token[0] = '\0';
        config->search_brave_key[0] = '\0';
        config->search_tavily_key[0] = '\0';
        (void)strlcpy(config->search_http_allowlist, COMPANION_S3_ESPCLAW_SEARCH_HTTP_ALLOWLIST,
                      sizeof(config->search_http_allowlist));
        cleared = app_config_save(config) == ESP_OK;
    }
    if (cleared) {
        fill_status(config, status);
    }
    free_config(config);
    return cleared;
}
#else
bool companion_s3_espclaw_provider_provisioning_target_init(
    companion_s3_espclaw_provider_status_t *status) {
    (void)status;
    return false;
}

bool companion_s3_espclaw_provider_provisioning_target_store(
    void *context, const companion_s3_espclaw_provider_request_t *request,
    companion_s3_espclaw_provider_status_t *status) {
    (void)context;
    (void)request;
    (void)status;
    return false;
}

bool companion_s3_espclaw_provider_provisioning_target_clear(
    void *context, companion_s3_espclaw_provider_status_t *status) {
    (void)context;
    (void)status;
    return false;
}
#endif
