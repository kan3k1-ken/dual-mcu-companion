#include "xiaozhi_mcp_catalog.h"

#include "cJSON.h"

#include <stdio.h>
#include <string.h>

typedef struct {
    const char *name;
} tool_descriptor_t;

static bool registry_execute(void *context, const char *tool_name, const char *input_json,
                             const char *session_id, uint32_t request_id, uint32_t now_ms,
                             char *output, size_t output_size);

static const tool_descriptor_t descriptors[] = {
    {"status.get"}, {"environment.get"}, {"camera.take_photo"}, {"audio.speak"}, {"robot.intent"},
};

static const char *const official_visible_groups[] = {"cap_web_search"};

static bool json_safe_session_id(const char *session_id) {
    size_t index = 0U;

    if (session_id == NULL || session_id[0] == '\0') {
        return false;
    }
    while (session_id[index] != '\0') {
        const unsigned char character = (unsigned char)session_id[index];

        if (!((character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z') ||
              (character >= '0' && character <= '9') || character == '-' || character == '_' ||
              character == '.')) {
            return false;
        }
        ++index;
    }
    return index <= COMPANION_S3_ESPCLAW_CAP_SESSION_ID_MAX;
}

static const tool_descriptor_t *find_descriptor(const char *name) {
    size_t index;

    if (name == NULL) {
        return NULL;
    }
    for (index = 0U; index < sizeof(descriptors) / sizeof(descriptors[0]); ++index) {
        if (strcmp(name, descriptors[index].name) == 0) {
            return &descriptors[index];
        }
    }
    return NULL;
}

static bool official_session_matches(const companion_s3_xiaozhi_mcp_catalog_t *catalog,
                                     const char *session_id) {
    return catalog != NULL && catalog->official_session_bound && session_id != NULL &&
           strcmp(catalog->official_session_id, session_id) == 0;
}

static bool tools_array_has_name(const cJSON *tools, const char *name) {
    const cJSON *tool;

    if (!cJSON_IsArray(tools) || name == NULL) {
        return false;
    }
    cJSON_ArrayForEach(tool, tools) {
        const cJSON *item_name = cJSON_GetObjectItemCaseSensitive(tool, "name");

        if (cJSON_IsString(item_name) && item_name->valuestring != NULL &&
            strcmp(item_name->valuestring, name) == 0) {
            return true;
        }
    }
    return false;
}

static bool merge_official_tools(char *local_json, size_t local_json_size,
                                 const char *official_json) {
    cJSON *local_root = NULL;
    cJSON *local_tools;
    cJSON *official_tools = NULL;
    const cJSON *official_tool;
    char *merged_json = NULL;
    bool merged = false;

    if (local_json == NULL || local_json_size == 0U || official_json == NULL) {
        return false;
    }
    local_root = cJSON_Parse(local_json);
    official_tools = cJSON_Parse(official_json);
    local_tools = local_root == NULL ? NULL : cJSON_GetObjectItemCaseSensitive(local_root, "tools");
    if (!cJSON_IsArray(local_tools) || !cJSON_IsArray(official_tools)) {
        goto cleanup;
    }

    cJSON_ArrayForEach(official_tool, official_tools) {
        const cJSON *name = cJSON_GetObjectItemCaseSensitive(official_tool, "name");
        const cJSON *description = cJSON_GetObjectItemCaseSensitive(official_tool, "description");
        const cJSON *input_schema = cJSON_GetObjectItemCaseSensitive(official_tool, "input_schema");
        cJSON *tool = NULL;
        cJSON *schema_copy = NULL;

        if (!cJSON_IsString(name) || name->valuestring == NULL || name->valuestring[0] == '\0' ||
            !cJSON_IsObject(input_schema) || tools_array_has_name(local_tools, name->valuestring)) {
            goto cleanup;
        }
        tool = cJSON_CreateObject();
        schema_copy = cJSON_Duplicate(input_schema, true);
        if (tool == NULL || schema_copy == NULL ||
            cJSON_AddStringToObject(tool, "name", name->valuestring) == NULL ||
            cJSON_AddStringToObject(tool, "description",
                                    cJSON_IsString(description) && description->valuestring != NULL
                                        ? description->valuestring
                                        : "") == NULL) {
            cJSON_Delete(tool);
            cJSON_Delete(schema_copy);
            goto cleanup;
        }
        cJSON_AddItemToObject(tool, "inputSchema", schema_copy);
        cJSON_AddItemToArray(local_tools, tool);
    }
    merged_json = cJSON_PrintUnformatted(local_root);
    if (merged_json != NULL) {
        const size_t merged_bytes = strlen(merged_json);

        if (merged_bytes < local_json_size) {
            (void)memcpy(local_json, merged_json, merged_bytes + 1U);
            merged = true;
        }
    }

cleanup:
    cJSON_free(merged_json);
    cJSON_Delete(official_tools);
    cJSON_Delete(local_root);
    return merged;
}

static const companion_s3_espclaw_cap_descriptor_t registry_descriptors[] = {
    {"status", "status.get", "status",
     "Get the current robot status through the authorized ESP-Claw capability.",
     "{\"type\":\"object\",\"properties\":{}}", true, registry_execute},
    {"environment", "environment.get", "environment",
     "Get bounded environment status through the authorized capability.",
     "{\"type\":\"object\",\"properties\":{}}", true, registry_execute},
    {"camera", "camera.take_photo", "camera",
     "Capture the current photo only when privacy and session policy allow it.",
     "{\"type\":\"object\",\"properties\":{}}", true, registry_execute},
    {"audio", "audio.speak", "audio",
     "Request a spoken response through the authorized robot audio route.",
     "{\"type\":\"object\",\"properties\":{}}", true, registry_execute},
    {"intent", "robot.intent", "intent",
     "Submit one bounded high-level intent to the U5 safety arbiter.",
     "{\"type\":\"object\",\"properties\":{\"intent\":{\"type\":\"integer\",\"minimum\":0,"
     "\"maximum\":9}},\"required\":[\"intent\"]}",
     true, registry_execute},
};

static const companion_s3_espclaw_cap_group_t registry_group = {
    .group_id = "companion_core",
    .plugin_name = "companion-core",
    .version = "1.0.0",
    .descriptors = registry_descriptors,
    .descriptor_count = sizeof(registry_descriptors) / sizeof(registry_descriptors[0]),
};

static bool registry_execute(void *context, const char *tool_name, const char *input_json,
                             const char *session_id, uint32_t request_id, uint32_t now_ms,
                             char *output, size_t output_size) {
    companion_s3_xiaozhi_mcp_catalog_t *catalog = context;
    (void)session_id;
    if (catalog == NULL || catalog->call == NULL) {
        return false;
    }
    return catalog->call(catalog->context, tool_name, input_json, request_id, now_ms, output,
                         output_size);
}

bool companion_s3_xiaozhi_mcp_catalog_init(companion_s3_xiaozhi_mcp_catalog_t *catalog,
                                           companion_s3_xiaozhi_mcp_call_fn call, void *context) {
    if (catalog == NULL || call == NULL) {
        return false;
    }
    *catalog = (companion_s3_xiaozhi_mcp_catalog_t){.call = call, .context = context};
    if (!companion_s3_espclaw_cap_registry_init(&catalog->registry) ||
        !companion_s3_espclaw_cap_registry_set_execute_context(&catalog->registry, catalog) ||
        !companion_s3_espclaw_cap_registry_register_group(&catalog->registry, &registry_group)) {
        return false;
    }
    if (!companion_s3_espclaw_cap_registry_start_all(&catalog->registry)) {
        return false;
    }
    catalog->initialized = true;
    return true;
}

bool companion_s3_xiaozhi_mcp_catalog_set_official_backend(
    companion_s3_xiaozhi_mcp_catalog_t *catalog,
    const companion_s3_xiaozhi_mcp_official_backend_t *backend, void *backend_context) {
    if (catalog == NULL || !catalog->initialized || backend == NULL ||
        backend->bind_session == NULL || backend->clear_session == NULL ||
        backend->build_tools_json == NULL || backend->free_json == NULL || backend->call == NULL ||
        backend->take_result == NULL || backend->cancel == NULL ||
        catalog->official_backend != NULL || catalog->official_session_bound) {
        return false;
    }
    catalog->official_backend = backend;
    catalog->official_backend_context = backend_context;
    return true;
}

bool companion_s3_xiaozhi_mcp_catalog_bind_session(companion_s3_xiaozhi_mcp_catalog_t *catalog,
                                                   const char *session_id) {
    static const char *const visible_groups[] = {"companion_core"};
    bool local_bound;

    if (catalog == NULL || !catalog->initialized) {
        return false;
    }
    local_bound = companion_s3_espclaw_cap_registry_set_session_llm_visible_groups(
        &catalog->registry, session_id, visible_groups,
        sizeof(visible_groups) / sizeof(visible_groups[0]));
    if (!local_bound || catalog->official_backend == NULL) {
        return local_bound;
    }
    if (catalog->official_session_bound) {
        catalog->official_backend->clear_session(catalog->official_backend_context,
                                                 catalog->official_session_id);
        catalog->official_session_bound = false;
        catalog->official_session_id[0] = '\0';
    }
    if (catalog->official_backend->bind_session(
            catalog->official_backend_context, session_id, official_visible_groups,
            sizeof(official_visible_groups) / sizeof(official_visible_groups[0])) &&
        strlen(session_id) <= COMPANION_S3_ESPCLAW_CAP_SESSION_ID_MAX) {
        (void)strcpy(catalog->official_session_id, session_id);
        catalog->official_session_bound = true;
    }
    return true;
}

void companion_s3_xiaozhi_mcp_catalog_clear_session(companion_s3_xiaozhi_mcp_catalog_t *catalog,
                                                    const char *session_id) {
    if (catalog != NULL && catalog->initialized) {
        companion_s3_espclaw_cap_registry_clear_session_llm_visible_groups(&catalog->registry,
                                                                           session_id);
        if (catalog->official_backend != NULL && official_session_matches(catalog, session_id)) {
            catalog->official_backend->clear_session(catalog->official_backend_context,
                                                     catalog->official_session_id);
            catalog->official_session_bound = false;
            catalog->official_session_id[0] = '\0';
        }
    }
}

bool companion_s3_xiaozhi_mcp_catalog_build_tools(const companion_s3_xiaozhi_mcp_catalog_t *catalog,
                                                  const char *session_id, char *output,
                                                  size_t output_size) {
    if (catalog == NULL || !catalog->initialized || session_id == NULL || session_id[0] == '\0' ||
        output == NULL || output_size == 0U) {
        return false;
    }
    if (!companion_s3_espclaw_cap_registry_build_tools(&catalog->registry, session_id, output,
                                                       output_size)) {
        return false;
    }
    if (catalog->official_backend != NULL && official_session_matches(catalog, session_id)) {
        char *official_json = catalog->official_backend->build_tools_json(
            catalog->official_backend_context, session_id);

        if (official_json != NULL) {
            (void)merge_official_tools(output, output_size, official_json);
            catalog->official_backend->free_json(catalog->official_backend_context, official_json);
        }
    }
    return true;
}

companion_s3_xiaozhi_mcp_dispatch_result_t
companion_s3_xiaozhi_mcp_catalog_call(const companion_s3_xiaozhi_mcp_catalog_t *catalog,
                                      const char *session_id, const char *tool_name,
                                      const char *arguments_json, uint32_t request_id,
                                      uint32_t now_ms, char *output, size_t output_size) {
    char call_output[COMPANION_S3_XIAOZHI_MCP_JSON_MAX];
    char official_arguments[COMPANION_S3_XIAOZHI_MCP_JSON_MAX];
    const char *dispatch_arguments = arguments_json;
    int written;

    if (catalog == NULL || !catalog->initialized || catalog->call == NULL || session_id == NULL ||
        session_id[0] == '\0' || tool_name == NULL || arguments_json == NULL || output == NULL ||
        output_size == 0U || request_id == 0U || now_ms == 0U) {
        return COMPANION_S3_XIAOZHI_MCP_DISPATCH_REJECTED;
    }
    if (find_descriptor(tool_name) == NULL) {
        if (catalog->official_backend == NULL || !official_session_matches(catalog, session_id)) {
            return COMPANION_S3_XIAOZHI_MCP_DISPATCH_REJECTED;
        }
        if (strcmp(tool_name, "web_search") == 0) {
            cJSON *arguments = cJSON_Parse(arguments_json);
            const cJSON *query =
                arguments == NULL ? NULL : cJSON_GetObjectItemCaseSensitive(arguments, "query");
            const cJSON *search_query =
                arguments == NULL ? NULL
                                  : cJSON_GetObjectItemCaseSensitive(arguments, "search_query");
            if (cJSON_IsObject(arguments) && !cJSON_IsString(query) &&
                cJSON_IsString(search_query) && search_query->valuestring != NULL) {
                if (cJSON_AddStringToObject(arguments, "query", search_query->valuestring) ==
                    NULL) {
                    cJSON_Delete(arguments);
                    return COMPANION_S3_XIAOZHI_MCP_DISPATCH_REJECTED;
                }
                cJSON_DeleteItemFromObjectCaseSensitive(arguments, "search_query");
                cJSON_DeleteItemFromObjectCaseSensitive(arguments, "search_recency_filter");
                dispatch_arguments = cJSON_PrintUnformatted(arguments);
                if (dispatch_arguments == NULL ||
                    strlen(dispatch_arguments) >= sizeof(official_arguments)) {
                    cJSON_free((void *)dispatch_arguments);
                    cJSON_Delete(arguments);
                    return COMPANION_S3_XIAOZHI_MCP_DISPATCH_REJECTED;
                }
                (void)strcpy(official_arguments, dispatch_arguments);
                cJSON_free((void *)dispatch_arguments);
                dispatch_arguments = official_arguments;
            }
            cJSON_Delete(arguments);
        }
        return catalog->official_backend->call(catalog->official_backend_context, session_id,
                                               tool_name, dispatch_arguments, request_id, now_ms,
                                               output, output_size);
    }
    if (!companion_s3_espclaw_cap_registry_call(&catalog->registry, tool_name, arguments_json,
                                                session_id, request_id, now_ms, call_output,
                                                sizeof(call_output))) {
        return COMPANION_S3_XIAOZHI_MCP_DISPATCH_REJECTED;
    }
    if (strcmp(tool_name, "status.get") == 0) {
        cJSON *status_result = cJSON_Parse(call_output);
        const bool valid_result =
            cJSON_IsObject(status_result) &&
            cJSON_IsArray(cJSON_GetObjectItemCaseSensitive(status_result, "content")) &&
            cJSON_IsBool(cJSON_GetObjectItemCaseSensitive(status_result, "isError"));
        cJSON_Delete(status_result);
        if (!valid_result || strlen(call_output) >= output_size) {
            return COMPANION_S3_XIAOZHI_MCP_DISPATCH_REJECTED;
        }
        (void)strcpy(output, call_output);
        return COMPANION_S3_XIAOZHI_MCP_DISPATCH_COMPLETE;
    }
    /* The target callback confirms bounded policy admission and handoff only.
     * Do not expose its implementation payload as a completed device action:
     * the correlated U5 decision is reported separately by the target owner. */
    written = snprintf(
        output, output_size,
        "{\"content\":[{\"type\":\"text\",\"text\":\"Request accepted; awaiting device safety "
        "decision.\"}],"
        "\"isError\":false,\"_meta\":{\"companion\":{\"state\":\"pending\",\"request_id\":%u}}}",
        (unsigned)request_id);
    return written > 0 && (size_t)written < output_size
               ? COMPANION_S3_XIAOZHI_MCP_DISPATCH_COMPLETE
               : COMPANION_S3_XIAOZHI_MCP_DISPATCH_REJECTED;
}

bool companion_s3_xiaozhi_mcp_catalog_take_official_result(
    const companion_s3_xiaozhi_mcp_catalog_t *catalog, const char *session_id, uint32_t *request_id,
    char *output, size_t output_size) {
    return catalog != NULL && catalog->initialized && catalog->official_backend != NULL &&
           official_session_matches(catalog, session_id) && request_id != NULL && output != NULL &&
           output_size > 0U &&
           catalog->official_backend->take_result(catalog->official_backend_context, session_id,
                                                  request_id, output, output_size);
}

bool companion_s3_xiaozhi_mcp_catalog_cancel_official_call(
    const companion_s3_xiaozhi_mcp_catalog_t *catalog, const char *session_id,
    uint32_t request_id) {
    return catalog != NULL && catalog->initialized && catalog->official_backend != NULL &&
           official_session_matches(catalog, session_id) && request_id != 0U &&
           catalog->official_backend->cancel(catalog->official_backend_context, session_id,
                                             request_id);
}

bool companion_s3_xiaozhi_mcp_wrap_result(const char *session_id, int request_id,
                                          const char *result_json, char *output,
                                          size_t output_size) {
    int written;

    if (!json_safe_session_id(session_id) || request_id < 0 || result_json == NULL ||
        output == NULL || output_size == 0U) {
        return false;
    }
    written = snprintf(output, output_size,
                       "{\"session_id\":\"%s\",\"type\":\"mcp\",\"payload\":{"
                       "\"jsonrpc\":\"2.0\",\"id\":%d,\"result\":%s}}",
                       session_id, request_id, result_json);
    return written > 0 && (size_t)written < output_size;
}

bool companion_s3_xiaozhi_mcp_wrap_tool_result_notification(const char *session_id,
                                                            uint32_t request_id, bool accepted,
                                                            uint32_t reason, char *output,
                                                            size_t output_size) {
    const int written =
        !json_safe_session_id(session_id) || request_id == 0U || output == NULL || output_size == 0U
            ? -1
            : snprintf(output, output_size,
                       "{\"session_id\":\"%s\",\"type\":\"mcp\",\"payload\":{"
                       "\"jsonrpc\":\"2.0\",\"method\":\"notifications/tools/call_result\","
                       "\"params\":{\"request_id\":%u,\"accepted\":%s,\"reason\":%u}}}",
                       session_id, (unsigned)request_id, accepted ? "true" : "false",
                       (unsigned)reason);

    return written > 0 && (size_t)written < output_size;
}

bool companion_s3_xiaozhi_mcp_wrap_tool_result(const char *session_id, uint32_t request_id,
                                               bool accepted, uint32_t reason, char *output,
                                               size_t output_size) {
    char result[COMPANION_S3_XIAOZHI_MCP_JSON_MAX];
    const char *message;
    int result_written;

    if (!json_safe_session_id(session_id) || request_id == 0U || output == NULL ||
        output_size == 0U) {
        return false;
    }
    if (accepted) {
        message = "ESP-Claw request accepted by the U5 safety arbiter.";
    } else if (reason == COMPANION_S3_XIAOZHI_MCP_U5_DECISION_TIMEOUT_REASON) {
        message = "ESP-Claw request timed out waiting for the U5 safety arbiter.";
    } else {
        message = "ESP-Claw request rejected by the U5 safety arbiter.";
    }
    result_written = snprintf(result, sizeof(result),
                              "{\"content\":[{\"type\":\"text\",\"text\":\"%s\"}],\"isError\":%s,"
                              "\"_meta\":{\"companion\":{\"reason\":%u}}}",
                              message, accepted ? "false" : "true", (unsigned)reason);
    if (result_written <= 0 || (size_t)result_written >= sizeof(result)) {
        return false;
    }
    return companion_s3_xiaozhi_mcp_wrap_result(session_id, (int)request_id, result, output,
                                                output_size);
}
