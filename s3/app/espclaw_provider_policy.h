#ifndef COMPANION_S3_ESPCLAW_PROVIDER_POLICY_H
#define COMPANION_S3_ESPCLAW_PROVIDER_POLICY_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool brave_configured;
    bool tavily_configured;
} companion_s3_espclaw_provider_policy_t;

void companion_s3_espclaw_provider_policy_init(companion_s3_espclaw_provider_policy_t *policy,
                                               const char *brave_key, const char *tavily_key);
bool companion_s3_espclaw_provider_policy_has_credentials(
    const companion_s3_espclaw_provider_policy_t *policy);
bool companion_s3_espclaw_provider_policy_select_groups(
    const companion_s3_espclaw_provider_policy_t *policy, const char *const *requested_groups,
    size_t requested_group_count, const char **selected_groups, size_t selected_group_capacity,
    size_t *selected_group_count);
bool companion_s3_espclaw_provider_policy_group_allowed(
    const companion_s3_espclaw_provider_policy_t *policy, const char *group_id);
bool companion_s3_espclaw_provider_policy_tool_allowed(
    const companion_s3_espclaw_provider_policy_t *policy, const char *tool_name);

/* Returns a newly allocated raw MCP tools array containing only tools allowed
 * on the restricted Xiaozhi route. The caller owns the returned buffer. */
char *companion_s3_espclaw_provider_policy_filter_tools_json(
    const companion_s3_espclaw_provider_policy_t *policy, const char *tools_json);

/* Empty configuration selects all application-approved software modules.
 * Explicit configuration is intersected with that allowlist. Direct hardware
 * and unknown modules never cross this runtime policy boundary. */
bool companion_s3_espclaw_provider_policy_apply_lua_modules(const char *configured_modules,
                                                            char *output, size_t output_size);

#ifdef __cplusplus
}
#endif

#endif
