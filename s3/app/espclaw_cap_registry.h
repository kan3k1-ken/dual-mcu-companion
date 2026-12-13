#ifndef COMPANION_S3_ESPCLAW_CAP_REGISTRY_H
#define COMPANION_S3_ESPCLAW_CAP_REGISTRY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_S3_ESPCLAW_CAP_MAX_GROUPS 8U
#define COMPANION_S3_ESPCLAW_CAP_MAX_DESCRIPTORS 16U
#define COMPANION_S3_ESPCLAW_CAP_MAX_SESSION_VISIBILITIES 4U
#define COMPANION_S3_ESPCLAW_CAP_SESSION_ID_MAX 96U
#define COMPANION_S3_ESPCLAW_CAP_GROUP_ID_MAX 48U

typedef bool (*companion_s3_espclaw_cap_lifecycle_fn)(void *context);
typedef bool (*companion_s3_espclaw_cap_execute_fn)(void *context, const char *tool_name,
                                                    const char *input_json, const char *session_id,
                                                    uint32_t request_id, uint32_t now_ms,
                                                    char *output, size_t output_size);

typedef enum {
    COMPANION_S3_ESPCLAW_CAP_REGISTERED = 0,
    COMPANION_S3_ESPCLAW_CAP_STARTED,
    COMPANION_S3_ESPCLAW_CAP_DISABLED,
} companion_s3_espclaw_cap_state_t;

typedef struct {
    const char *id;
    const char *name;
    const char *family;
    const char *description;
    const char *input_schema_json;
    bool callable_by_llm;
    companion_s3_espclaw_cap_execute_fn execute;
} companion_s3_espclaw_cap_descriptor_t;

typedef struct {
    const char *group_id;
    const char *plugin_name;
    const char *version;
    const companion_s3_espclaw_cap_descriptor_t *descriptors;
    size_t descriptor_count;
    companion_s3_espclaw_cap_lifecycle_fn group_init;
    companion_s3_espclaw_cap_lifecycle_fn group_start;
    companion_s3_espclaw_cap_lifecycle_fn group_stop;
    void *lifecycle_context;
} companion_s3_espclaw_cap_group_t;

typedef struct {
    const companion_s3_espclaw_cap_descriptor_t *descriptor;
    const companion_s3_espclaw_cap_group_t *group;
    companion_s3_espclaw_cap_state_t state;
} companion_s3_espclaw_cap_registered_descriptor_t;

typedef struct {
    const companion_s3_espclaw_cap_group_t *group;
    companion_s3_espclaw_cap_state_t state;
} companion_s3_espclaw_cap_registered_group_t;

typedef struct {
    char session_id[COMPANION_S3_ESPCLAW_CAP_SESSION_ID_MAX + 1U];
    char visible_groups[COMPANION_S3_ESPCLAW_CAP_MAX_GROUPS]
                       [COMPANION_S3_ESPCLAW_CAP_GROUP_ID_MAX + 1U];
    size_t visible_group_count;
    bool active;
} companion_s3_espclaw_cap_session_visibility_t;

typedef struct {
    companion_s3_espclaw_cap_registered_descriptor_t
        descriptors[COMPANION_S3_ESPCLAW_CAP_MAX_DESCRIPTORS];
    companion_s3_espclaw_cap_registered_group_t groups[COMPANION_S3_ESPCLAW_CAP_MAX_GROUPS];
    const char *visible_groups[COMPANION_S3_ESPCLAW_CAP_MAX_GROUPS];
    companion_s3_espclaw_cap_session_visibility_t
        session_visibilities[COMPANION_S3_ESPCLAW_CAP_MAX_SESSION_VISIBILITIES];
    size_t descriptor_count;
    size_t group_count;
    size_t visible_group_count;
    void *execute_context;
    bool initialized;
    bool started;
} companion_s3_espclaw_cap_registry_t;

bool companion_s3_espclaw_cap_registry_init(companion_s3_espclaw_cap_registry_t *registry);
bool companion_s3_espclaw_cap_registry_register_group(
    companion_s3_espclaw_cap_registry_t *registry, const companion_s3_espclaw_cap_group_t *group);
bool companion_s3_espclaw_cap_registry_set_execute_context(
    companion_s3_espclaw_cap_registry_t *registry, void *context);
bool companion_s3_espclaw_cap_registry_set_llm_visible_groups(
    companion_s3_espclaw_cap_registry_t *registry, const char *const *group_ids, size_t count);
bool companion_s3_espclaw_cap_registry_set_session_llm_visible_groups(
    companion_s3_espclaw_cap_registry_t *registry, const char *session_id,
    const char *const *group_ids, size_t count);
void companion_s3_espclaw_cap_registry_clear_session_llm_visible_groups(
    companion_s3_espclaw_cap_registry_t *registry, const char *session_id);
bool companion_s3_espclaw_cap_registry_start_all(companion_s3_espclaw_cap_registry_t *registry);
bool companion_s3_espclaw_cap_registry_stop_all(companion_s3_espclaw_cap_registry_t *registry);
bool companion_s3_espclaw_cap_registry_build_tools(
    const companion_s3_espclaw_cap_registry_t *registry, const char *session_id, char *output,
    size_t output_size);
bool companion_s3_espclaw_cap_registry_call(const companion_s3_espclaw_cap_registry_t *registry,
                                            const char *tool_name, const char *input_json,
                                            const char *session_id, uint32_t request_id,
                                            uint32_t now_ms, char *output, size_t output_size);

#endif
