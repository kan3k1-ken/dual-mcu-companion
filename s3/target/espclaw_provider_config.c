#include "espclaw_provider_config.h"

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
#endif

bool companion_s3_espclaw_provider_config_load(app_claw_config_t *config,
                                               companion_s3_espclaw_provider_policy_t *policy) {
    if (config == NULL || policy == NULL) {
        return false;
    }
    (void)memset(config, 0, sizeof(*config));
    companion_s3_espclaw_provider_policy_init(policy, "", "");

#if defined(CONFIG_NVS_ENCRYPTION) && CONFIG_NVS_ENCRYPTION
    app_config_t *stored =
        heap_caps_calloc(1U, sizeof(*stored), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    bool loaded = false;

    if (stored != NULL && app_config_init() == ESP_OK && app_config_load(stored) == ESP_OK) {
        app_config_to_claw(stored, config);
        (void)strlcpy(config->search_http_allowlist, COMPANION_S3_ESPCLAW_SEARCH_HTTP_ALLOWLIST,
                      sizeof(config->search_http_allowlist));
        companion_s3_espclaw_provider_policy_init(policy, config->search_brave_key,
                                                  config->search_tavily_key);
        loaded = true;
    }
    if (stored != NULL) {
        secure_clear(stored, sizeof(*stored));
        heap_caps_free(stored);
    }
    return loaded;
#else
    return false;
#endif
}
