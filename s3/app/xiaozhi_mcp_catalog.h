#ifndef COMPANION_S3_XIAOZHI_MCP_CATALOG_H
#define COMPANION_S3_XIAOZHI_MCP_CATALOG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "espclaw_cap_registry.h"

#define COMPANION_S3_XIAOZHI_MCP_JSON_MAX 1536U
#define COMPANION_S3_XIAOZHI_MCP_OFFICIAL_BACKEND_API 3
#define COMPANION_S3_XIAOZHI_MCP_U5_DECISION_TIMEOUT_REASON UINT32_C(0xFFFF)

typedef enum {
    COMPANION_S3_XIAOZHI_MCP_DISPATCH_REJECTED = 0,
    COMPANION_S3_XIAOZHI_MCP_DISPATCH_COMPLETE,
    COMPANION_S3_XIAOZHI_MCP_DISPATCH_DEFERRED
} companion_s3_xiaozhi_mcp_dispatch_result_t;

typedef bool (*companion_s3_xiaozhi_mcp_call_fn)(void *context, const char *tool_name,
                                                 const char *arguments_json, uint32_t request_id,
                                                 uint32_t now_ms, char *output, size_t output_size);

typedef struct {
    bool (*bind_session)(void *context, const char *session_id, const char *const *visible_groups,
                         size_t visible_group_count);
    void (*clear_session)(void *context, const char *session_id);
    char *(*build_tools_json)(void *context, const char *session_id);
    void (*free_json)(void *context, char *json);
    companion_s3_xiaozhi_mcp_dispatch_result_t (*call)(void *context, const char *session_id,
                                                       const char *tool_name,
                                                       const char *arguments_json,
                                                       uint32_t request_id, uint32_t now_ms,
                                                       char *output, size_t output_size);
    bool (*take_result)(void *context, const char *session_id, uint32_t *request_id, char *output,
                        size_t output_size);
    bool (*cancel)(void *context, const char *session_id, uint32_t request_id);
} companion_s3_xiaozhi_mcp_official_backend_t;

typedef struct {
    companion_s3_xiaozhi_mcp_call_fn call;
    void *context;
    companion_s3_espclaw_cap_registry_t registry;
    const companion_s3_xiaozhi_mcp_official_backend_t *official_backend;
    void *official_backend_context;
    char official_session_id[COMPANION_S3_ESPCLAW_CAP_SESSION_ID_MAX + 1U];
    bool official_session_bound;
    bool initialized;
} companion_s3_xiaozhi_mcp_catalog_t;

bool companion_s3_xiaozhi_mcp_catalog_init(companion_s3_xiaozhi_mcp_catalog_t *catalog,
                                           companion_s3_xiaozhi_mcp_call_fn call, void *context);

bool companion_s3_xiaozhi_mcp_catalog_set_official_backend(
    companion_s3_xiaozhi_mcp_catalog_t *catalog,
    const companion_s3_xiaozhi_mcp_official_backend_t *backend, void *backend_context);

bool companion_s3_xiaozhi_mcp_catalog_bind_session(companion_s3_xiaozhi_mcp_catalog_t *catalog,
                                                   const char *session_id);
void companion_s3_xiaozhi_mcp_catalog_clear_session(companion_s3_xiaozhi_mcp_catalog_t *catalog,
                                                    const char *session_id);

/* Output is the official Xiaozhi McpServer result object, containing only
 * descriptor-backed tools and bounded JSON schemas visible to this server
 * session. */
bool companion_s3_xiaozhi_mcp_catalog_build_tools(const companion_s3_xiaozhi_mcp_catalog_t *catalog,
                                                  const char *session_id, char *output,
                                                  size_t output_size);

companion_s3_xiaozhi_mcp_dispatch_result_t
companion_s3_xiaozhi_mcp_catalog_call(const companion_s3_xiaozhi_mcp_catalog_t *catalog,
                                      const char *session_id, const char *tool_name,
                                      const char *arguments_json, uint32_t request_id,
                                      uint32_t now_ms, char *output, size_t output_size);

bool companion_s3_xiaozhi_mcp_catalog_take_official_result(
    const companion_s3_xiaozhi_mcp_catalog_t *catalog, const char *session_id, uint32_t *request_id,
    char *output, size_t output_size);

bool companion_s3_xiaozhi_mcp_catalog_cancel_official_call(
    const companion_s3_xiaozhi_mcp_catalog_t *catalog, const char *session_id, uint32_t request_id);

/* Wrap one already-serialized MCP result object in the official Xiaozhi
 * envelope. The result JSON remains a complete object, as returned by the
 * upstream McpServer result builders. */
bool companion_s3_xiaozhi_mcp_wrap_result(const char *session_id, int request_id,
                                          const char *result_json, char *output,
                                          size_t output_size);

/* Encodes a credential-free completion notification for a pending bounded
 * tool call. It deliberately carries no tool arguments, token, UART payload,
 * or device data. */
bool companion_s3_xiaozhi_mcp_wrap_tool_result_notification(const char *session_id,
                                                            uint32_t request_id, bool accepted,
                                                            uint32_t reason, char *output,
                                                            size_t output_size);

/* Encodes the final synchronous MCP result/error after the target owner has
 * completed its bounded safety decision. */
bool companion_s3_xiaozhi_mcp_wrap_tool_result(const char *session_id, uint32_t request_id,
                                               bool accepted, uint32_t reason, char *output,
                                               size_t output_size);

#endif
