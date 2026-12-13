#include "espclaw_cap_registry.h"

#include <stdio.h>
#include <string.h>

static const companion_s3_espclaw_cap_registered_descriptor_t *
find_descriptor(const companion_s3_espclaw_cap_registry_t *registry, const char *tool_name) {
    size_t index;

    if (registry == NULL || tool_name == NULL) {
        return NULL;
    }
    for (index = 0U; index < registry->descriptor_count; ++index) {
        const companion_s3_espclaw_cap_registered_descriptor_t *entry =
            &registry->descriptors[index];
        if (strcmp(entry->descriptor->id, tool_name) == 0 ||
            strcmp(entry->descriptor->name, tool_name) == 0) {
            return entry;
        }
    }
    return NULL;
}

static bool group_visible(const companion_s3_espclaw_cap_registry_t *registry,
                          const char *group_id) {
    size_t index;

    for (index = 0U; index < registry->visible_group_count; ++index) {
        if (strcmp(registry->visible_groups[index], group_id) == 0) {
            return true;
        }
    }
    return false;
}

static bool valid_session_id(const char *session_id) {
    size_t index = 0U;

    if (session_id == NULL) {
        return false;
    }
    while (index <= COMPANION_S3_ESPCLAW_CAP_SESSION_ID_MAX && session_id[index] != '\0') {
        const unsigned char character = (unsigned char)session_id[index];

        if (character < 0x20U || character == 0x7FU) {
            return false;
        }
        ++index;
    }
    return index != 0U && index <= COMPANION_S3_ESPCLAW_CAP_SESSION_ID_MAX;
}

static companion_s3_espclaw_cap_session_visibility_t *
find_session_visibility(companion_s3_espclaw_cap_registry_t *registry, const char *session_id) {
    size_t index;

    if (registry == NULL || session_id == NULL) {
        return NULL;
    }
    for (index = 0U; index < COMPANION_S3_ESPCLAW_CAP_MAX_SESSION_VISIBILITIES; ++index) {
        companion_s3_espclaw_cap_session_visibility_t *visibility =
            &registry->session_visibilities[index];
        if (visibility->active && strcmp(visibility->session_id, session_id) == 0) {
            return visibility;
        }
    }
    return NULL;
}

static const companion_s3_espclaw_cap_session_visibility_t *
find_session_visibility_const(const companion_s3_espclaw_cap_registry_t *registry,
                              const char *session_id) {
    size_t index;

    if (registry == NULL || session_id == NULL) {
        return NULL;
    }
    for (index = 0U; index < COMPANION_S3_ESPCLAW_CAP_MAX_SESSION_VISIBILITIES; ++index) {
        const companion_s3_espclaw_cap_session_visibility_t *visibility =
            &registry->session_visibilities[index];
        if (visibility->active && strcmp(visibility->session_id, session_id) == 0) {
            return visibility;
        }
    }
    return NULL;
}

static companion_s3_espclaw_cap_session_visibility_t *
find_free_session_visibility(companion_s3_espclaw_cap_registry_t *registry) {
    size_t index;

    if (registry == NULL) {
        return NULL;
    }
    for (index = 0U; index < COMPANION_S3_ESPCLAW_CAP_MAX_SESSION_VISIBILITIES; ++index) {
        if (!registry->session_visibilities[index].active) {
            return &registry->session_visibilities[index];
        }
    }
    return NULL;
}

static bool session_group_visible(const companion_s3_espclaw_cap_registry_t *registry,
                                  const char *session_id, const char *group_id) {
    const companion_s3_espclaw_cap_session_visibility_t *visibility;
    size_t index;

    if (registry == NULL || session_id == NULL || group_id == NULL) {
        return false;
    }
    visibility = find_session_visibility_const(registry, session_id);
    if (visibility == NULL) {
        return false;
    }
    for (index = 0U; index < visibility->visible_group_count; ++index) {
        if (strcmp(visibility->visible_groups[index], group_id) == 0) {
            return true;
        }
    }
    return false;
}

static bool descriptor_listable(const companion_s3_espclaw_cap_registry_t *registry,
                                const companion_s3_espclaw_cap_registered_descriptor_t *entry,
                                const char *session_id) {
    return registry != NULL && entry != NULL && entry->descriptor != NULL &&
           entry->state == COMPANION_S3_ESPCLAW_CAP_STARTED && entry->descriptor->callable_by_llm &&
           session_id != NULL && session_id[0] != '\0' &&
           (group_visible(registry, entry->group->group_id) ||
            session_group_visible(registry, session_id, entry->group->group_id));
}

bool companion_s3_espclaw_cap_registry_init(companion_s3_espclaw_cap_registry_t *registry) {
    if (registry == NULL || registry->initialized) {
        return false;
    }
    (void)memset(registry, 0, sizeof(*registry));
    registry->initialized = true;
    return true;
}

bool companion_s3_espclaw_cap_registry_register_group(
    companion_s3_espclaw_cap_registry_t *registry, const companion_s3_espclaw_cap_group_t *group) {
    size_t index;

    if (registry == NULL || !registry->initialized || group == NULL || group->group_id == NULL ||
        group->group_id[0] == '\0' || group->descriptors == NULL || group->descriptor_count == 0U ||
        group->descriptor_count >
            COMPANION_S3_ESPCLAW_CAP_MAX_DESCRIPTORS - registry->descriptor_count ||
        registry->group_count >= COMPANION_S3_ESPCLAW_CAP_MAX_GROUPS) {
        return false;
    }
    for (index = 0U; index < registry->group_count; ++index) {
        if (strcmp(registry->groups[index].group->group_id, group->group_id) == 0) {
            return false;
        }
    }
    registry->groups[registry->group_count++] = (companion_s3_espclaw_cap_registered_group_t){
        .group = group, .state = COMPANION_S3_ESPCLAW_CAP_REGISTERED};
    for (index = 0U; index < group->descriptor_count; ++index) {
        const companion_s3_espclaw_cap_descriptor_t *descriptor = &group->descriptors[index];
        if (descriptor->id == NULL || descriptor->name == NULL || descriptor->execute == NULL) {
            return false;
        }
        registry->descriptors[registry->descriptor_count++] =
            (companion_s3_espclaw_cap_registered_descriptor_t){
                .descriptor = descriptor,
                .group = group,
                .state = COMPANION_S3_ESPCLAW_CAP_REGISTERED};
    }
    return true;
}

bool companion_s3_espclaw_cap_registry_set_execute_context(
    companion_s3_espclaw_cap_registry_t *registry, void *context) {
    if (registry == NULL || !registry->initialized) {
        return false;
    }
    registry->execute_context = context;
    return true;
}

bool companion_s3_espclaw_cap_registry_set_llm_visible_groups(
    companion_s3_espclaw_cap_registry_t *registry, const char *const *group_ids, size_t count) {
    size_t index;

    if (registry == NULL || !registry->initialized || count > COMPANION_S3_ESPCLAW_CAP_MAX_GROUPS ||
        (count != 0U && group_ids == NULL)) {
        return false;
    }
    for (index = 0U; index < count; ++index) {
        if (group_ids[index] == NULL || group_ids[index][0] == '\0' ||
            strlen(group_ids[index]) > COMPANION_S3_ESPCLAW_CAP_GROUP_ID_MAX) {
            return false;
        }
    }
    (void)memcpy(registry->visible_groups, group_ids, count * sizeof(group_ids[0]));
    registry->visible_group_count = count;
    return true;
}

bool companion_s3_espclaw_cap_registry_set_session_llm_visible_groups(
    companion_s3_espclaw_cap_registry_t *registry, const char *session_id,
    const char *const *group_ids, size_t count) {
    companion_s3_espclaw_cap_session_visibility_t *visibility;
    size_t index;
    size_t session_length;

    if (registry == NULL || !registry->initialized || !valid_session_id(session_id) ||
        count > COMPANION_S3_ESPCLAW_CAP_MAX_GROUPS || (count != 0U && group_ids == NULL)) {
        return false;
    }
    for (index = 0U; index < count; ++index) {
        if (group_ids[index] == NULL || group_ids[index][0] == '\0' ||
            strlen(group_ids[index]) > COMPANION_S3_ESPCLAW_CAP_GROUP_ID_MAX) {
            return false;
        }
    }
    visibility = find_session_visibility(registry, session_id);
    if (count == 0U) {
        if (visibility != NULL) {
            (void)memset(visibility, 0, sizeof(*visibility));
        }
        return true;
    }
    if (visibility == NULL) {
        visibility = find_free_session_visibility(registry);
        if (visibility == NULL) {
            return false;
        }
    }
    session_length = strlen(session_id);
    (void)memset(visibility, 0, sizeof(*visibility));
    (void)memcpy(visibility->session_id, session_id, session_length + 1U);
    for (index = 0U; index < count; ++index) {
        (void)memcpy(visibility->visible_groups[index], group_ids[index],
                     strlen(group_ids[index]) + 1U);
    }
    visibility->visible_group_count = count;
    visibility->active = true;
    return true;
}

void companion_s3_espclaw_cap_registry_clear_session_llm_visible_groups(
    companion_s3_espclaw_cap_registry_t *registry, const char *session_id) {
    companion_s3_espclaw_cap_session_visibility_t *visibility;

    if (registry == NULL || !registry->initialized || session_id == NULL) {
        return;
    }
    visibility = find_session_visibility(registry, session_id);
    if (visibility != NULL) {
        (void)memset(visibility, 0, sizeof(*visibility));
    }
}

bool companion_s3_espclaw_cap_registry_start_all(companion_s3_espclaw_cap_registry_t *registry) {
    size_t index;

    if (registry == NULL || !registry->initialized) {
        return false;
    }
    for (index = 0U; index < registry->group_count; ++index) {
        const companion_s3_espclaw_cap_group_t *group = registry->groups[index].group;
        if (group->group_init != NULL && !group->group_init(group->lifecycle_context)) {
            return false;
        }
        if (group->group_start != NULL && !group->group_start(group->lifecycle_context)) {
            return false;
        }
        registry->groups[index].state = COMPANION_S3_ESPCLAW_CAP_STARTED;
    }
    for (index = 0U; index < registry->descriptor_count; ++index) {
        registry->descriptors[index].state = COMPANION_S3_ESPCLAW_CAP_STARTED;
    }
    registry->started = true;
    return true;
}

bool companion_s3_espclaw_cap_registry_stop_all(companion_s3_espclaw_cap_registry_t *registry) {
    size_t index;

    if (registry == NULL || !registry->initialized) {
        return false;
    }
    for (index = 0U; index < registry->group_count; ++index) {
        const companion_s3_espclaw_cap_group_t *group = registry->groups[index].group;
        if (group->group_stop != NULL && !group->group_stop(group->lifecycle_context)) {
            return false;
        }
        registry->groups[index].state = COMPANION_S3_ESPCLAW_CAP_DISABLED;
    }
    for (index = 0U; index < registry->descriptor_count; ++index) {
        registry->descriptors[index].state = COMPANION_S3_ESPCLAW_CAP_DISABLED;
    }
    registry->started = false;
    return true;
}

bool companion_s3_espclaw_cap_registry_build_tools(
    const companion_s3_espclaw_cap_registry_t *registry, const char *session_id, char *output,
    size_t output_size) {
    size_t index;
    size_t used = 0U;
    int written;
    bool first = true;

    if (registry == NULL || !registry->initialized || output == NULL || output_size == 0U ||
        session_id == NULL || session_id[0] == '\0') {
        return false;
    }
    written = snprintf(output, output_size, "{\"tools\":[");
    if (written < 0 || (size_t)written >= output_size) {
        return false;
    }
    used = (size_t)written;
    for (index = 0U; index < registry->descriptor_count; ++index) {
        const companion_s3_espclaw_cap_registered_descriptor_t *entry =
            &registry->descriptors[index];
        if (!descriptor_listable(registry, entry, session_id)) {
            continue;
        }
        written = snprintf(
            output + used, output_size - used,
            "%s{\"name\":\"%s\",\"description\":\"%s\",\"inputSchema\":%s}", first ? "" : ",",
            entry->descriptor->name,
            entry->descriptor->description == NULL ? "" : entry->descriptor->description,
            entry->descriptor->input_schema_json == NULL ? "{\"type\":\"object\",\"properties\":{}}"
                                                         : entry->descriptor->input_schema_json);
        if (written < 0 || (size_t)written >= output_size - used) {
            return false;
        }
        used += (size_t)written;
        first = false;
    }
    written = snprintf(output + used, output_size - used, "]}");
    return written > 0 && (size_t)written < output_size - used;
}

bool companion_s3_espclaw_cap_registry_call(const companion_s3_espclaw_cap_registry_t *registry,
                                            const char *tool_name, const char *input_json,
                                            const char *session_id, uint32_t request_id,
                                            uint32_t now_ms, char *output, size_t output_size) {
    const companion_s3_espclaw_cap_registered_descriptor_t *entry;

    if (registry == NULL || !registry->initialized || input_json == NULL || session_id == NULL ||
        session_id[0] == '\0' || request_id == 0U || now_ms == 0U || output == NULL ||
        output_size == 0U) {
        return false;
    }
    entry = find_descriptor(registry, tool_name);
    if (!descriptor_listable(registry, entry, session_id)) {
        return false;
    }
    return entry->descriptor->execute(registry->execute_context, entry->descriptor->name,
                                      input_json, session_id, request_id, now_ms, output,
                                      output_size);
}
