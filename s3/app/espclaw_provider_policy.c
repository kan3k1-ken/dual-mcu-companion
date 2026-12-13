#include "espclaw_provider_policy.h"

#include <string.h>

#include "cJSON.h"

#include <ctype.h>

static const char *const k_web_search_group = "cap_web_search";
static const char *const k_web_search_tool = "web_search";
static const char *const k_no_visible_group = "__none__";

static const char *const k_safe_lua_modules[] = {
    "delay", "image", "json", "system", "thread",
};

static const char *const k_privileged_or_peripheral_lua_modules[] = {
    "adc",          "gpio",
    "i2c",          "mcpwm",
    "pcnt",         "rmt",
    "touch",        "uart",
    "audio",        "board_manager",
    "button",       "ble",
    "ble_hid",      "camera",
    "display",      "environmental_sensor",
    "capability",   "event_publisher",
    "http_server",  "storage",
    "imu",          "ir",
    "knob",         "lcd",
    "lcd_touch",    "ledc",
    "led_strip",    "lvgl",
    "magnetometer", "sci",
    "vision",
};

static bool token_equals(const char *start, size_t length, const char *value) {
    return value != NULL && strlen(value) == length && strncmp(start, value, length) == 0;
}

static bool token_in_list(const char *start, size_t length, const char *const *values,
                          size_t value_count) {
    size_t index;

    for (index = 0U; index < value_count; ++index) {
        if (token_equals(start, length, values[index])) {
            return true;
        }
    }
    return false;
}

static bool append_module(char *output, size_t output_size, size_t *used, const char *module) {
    const size_t module_length = strlen(module);
    const size_t separator_length = *used == 0U ? 0U : 1U;

    if (*used + separator_length + module_length + 1U > output_size) {
        return false;
    }
    if (separator_length != 0U) {
        output[(*used)++] = ',';
    }
    (void)memcpy(output + *used, module, module_length);
    *used += module_length;
    output[*used] = '\0';
    return true;
}

void companion_s3_espclaw_provider_policy_init(companion_s3_espclaw_provider_policy_t *policy,
                                               const char *brave_key, const char *tavily_key) {
    if (policy == NULL) {
        return;
    }

    policy->brave_configured = brave_key != NULL && brave_key[0] != '\0';
    policy->tavily_configured = tavily_key != NULL && tavily_key[0] != '\0';
}

bool companion_s3_espclaw_provider_policy_has_credentials(
    const companion_s3_espclaw_provider_policy_t *policy) {
    return policy != NULL && (policy->brave_configured || policy->tavily_configured);
}

bool companion_s3_espclaw_provider_policy_select_groups(
    const companion_s3_espclaw_provider_policy_t *policy, const char *const *requested_groups,
    size_t requested_group_count, const char **selected_groups, size_t selected_group_capacity,
    size_t *selected_group_count) {
    bool web_search_requested = false;
    size_t index;

    if (policy == NULL || selected_group_count == NULL ||
        (requested_group_count > 0U && requested_groups == NULL)) {
        return false;
    }
    *selected_group_count = 0U;

    for (index = 0U; index < requested_group_count; ++index) {
        if (requested_groups[index] == NULL ||
            strcmp(requested_groups[index], k_web_search_group) != 0) {
            return false;
        }
        web_search_requested = true;
    }

    if (selected_groups == NULL || selected_group_capacity == 0U) {
        return false;
    }

    selected_groups[0] =
        web_search_requested && companion_s3_espclaw_provider_policy_has_credentials(policy)
            ? k_web_search_group
            : k_no_visible_group;
    *selected_group_count = 1U;
    return true;
}

bool companion_s3_espclaw_provider_policy_group_allowed(
    const companion_s3_espclaw_provider_policy_t *policy, const char *group_id) {
    return companion_s3_espclaw_provider_policy_has_credentials(policy) && group_id != NULL &&
           strcmp(group_id, k_web_search_group) == 0;
}

bool companion_s3_espclaw_provider_policy_tool_allowed(
    const companion_s3_espclaw_provider_policy_t *policy, const char *tool_name) {
    return companion_s3_espclaw_provider_policy_has_credentials(policy) && tool_name != NULL &&
           strcmp(tool_name, k_web_search_tool) == 0;
}

char *companion_s3_espclaw_provider_policy_filter_tools_json(
    const companion_s3_espclaw_provider_policy_t *policy, const char *tools_json) {
    cJSON *source = NULL;
    cJSON *filtered = NULL;
    cJSON *tool = NULL;
    char *output = NULL;

    if (policy == NULL || tools_json == NULL) {
        return NULL;
    }
    source = cJSON_Parse(tools_json);
    filtered = cJSON_CreateArray();
    if (!cJSON_IsArray(source) || filtered == NULL) {
        goto cleanup;
    }
    cJSON_ArrayForEach(tool, source) {
        const cJSON *name = cJSON_GetObjectItemCaseSensitive(tool, "name");
        cJSON *copy;

        if (!cJSON_IsObject(tool) || !cJSON_IsString(name) || name->valuestring == NULL) {
            goto cleanup;
        }
        if (!companion_s3_espclaw_provider_policy_tool_allowed(policy, name->valuestring)) {
            continue;
        }
        copy = cJSON_Duplicate(tool, true);
        if (copy == NULL) {
            goto cleanup;
        }
        cJSON_AddItemToArray(filtered, copy);
    }
    output = cJSON_PrintUnformatted(filtered);

cleanup:
    cJSON_Delete(filtered);
    cJSON_Delete(source);
    return output;
}

bool companion_s3_espclaw_provider_policy_apply_lua_modules(const char *configured_modules,
                                                            char *output, size_t output_size) {
    const size_t safe_count = sizeof(k_safe_lua_modules) / sizeof(k_safe_lua_modules[0]);
    const size_t denied_count = sizeof(k_privileged_or_peripheral_lua_modules) /
                                sizeof(k_privileged_or_peripheral_lua_modules[0]);
    char configured_copy[320];
    const char *cursor;
    size_t used = 0U;
    bool has_configured_token = false;

    if (configured_modules == NULL || output == NULL || output_size == 0U ||
        strlen(configured_modules) >= sizeof(configured_copy)) {
        return false;
    }
    (void)strcpy(configured_copy, configured_modules);
    output[0] = '\0';
    cursor = configured_copy;
    while (*cursor != '\0' && isspace((unsigned char)*cursor)) {
        ++cursor;
    }
    if (*cursor == '\0') {
        size_t index;
        for (index = 0U; index < safe_count; ++index) {
            if (!append_module(output, output_size, &used, k_safe_lua_modules[index])) {
                output[0] = '\0';
                return false;
            }
        }
        return true;
    }

    cursor = configured_copy;
    while (*cursor != '\0') {
        const char *start;
        const char *end;
        size_t length;

        while (*cursor == ',' || isspace((unsigned char)*cursor)) {
            ++cursor;
        }
        if (*cursor == '\0') {
            break;
        }
        start = cursor;
        while (*cursor != '\0' && *cursor != ',') {
            ++cursor;
        }
        end = cursor;
        while (end > start && isspace((unsigned char)end[-1])) {
            --end;
        }
        length = (size_t)(end - start);
        has_configured_token = true;
        if (token_in_list(start, length, k_safe_lua_modules, safe_count)) {
            char module[32];
            if (length >= sizeof(module)) {
                output[0] = '\0';
                return false;
            }
            (void)memcpy(module, start, length);
            module[length] = '\0';
            if (!append_module(output, output_size, &used, module)) {
                output[0] = '\0';
                return false;
            }
        } else if (!token_in_list(start, length, k_privileged_or_peripheral_lua_modules,
                                  denied_count)) {
            output[0] = '\0';
            return false;
        }
    }
    if (!has_configured_token) {
        return false;
    }
    if (used == 0U) {
        return append_module(output, output_size, &used, k_no_visible_group);
    }
    return true;
}
