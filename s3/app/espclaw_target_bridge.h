#ifndef COMPANION_S3_ESPCLAW_TARGET_BRIDGE_H
#define COMPANION_S3_ESPCLAW_TARGET_BRIDGE_H

#include "espclaw_agent_runtime.h"
#include "espclaw_extension_router.h"
#include "wechat_entry_adapter.h"
#include "xiaozhi_websocket_session.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef bool (*companion_s3_espclaw_target_frame_sink_fn)(void *context, const uint8_t *frame,
                                                          size_t frame_length, uint32_t request_id);

typedef struct {
    bool accepted;
    companion_s3_espclaw_agent_result_t agent;
} companion_s3_espclaw_target_result_t;

typedef struct {
    companion_s3_espclaw_agent_runtime_t agent;
    /* Xiaozhi uses a separate MEMBER policy/session. The WebSocket server
     * session string is kept next to the runtime so a bearer token can never
     * be mistaken for the LAN/WeChat administrator session. */
    companion_s3_espclaw_agent_runtime_t xiaozhi_agent;
    char xiaozhi_server_session_id[COMPANION_S3_XIAOZHI_SERVER_SESSION_ID_MAX + 1U];
    companion_s3_espclaw_extension_router_t extension_router;
    companion_s3_espclaw_target_frame_sink_fn sink;
    void *sink_context;
    uint32_t next_sequence;
    uint32_t next_xiaozhi_session_id;
    uint32_t next_xiaozhi_request_id;
    uint32_t xiaozhi_pending_request_id;
    uint32_t xiaozhi_pending_mcp_request_id;
    uint32_t request_now_ms;
    bool initialized;
} companion_s3_espclaw_target_bridge_t;

/* Target owner for normalized LAN/PWA and authenticated WeChat skills. It
 * emits only canonical high-level UART intent frames through the caller-owned
 * sink; it never parses text or accesses a peripheral itself. */
bool companion_s3_espclaw_target_bridge_init(companion_s3_espclaw_target_bridge_t *bridge,
                                             companion_s3_espclaw_target_frame_sink_fn sink,
                                             void *sink_context);

bool companion_s3_espclaw_target_bridge_set_session(companion_s3_espclaw_target_bridge_t *bridge,
                                                    companion_role_t role, uint32_t session_id,
                                                    uint32_t started_ms,
                                                    bool temporary_photo_granted);

void companion_s3_espclaw_target_bridge_clear_session(companion_s3_espclaw_target_bridge_t *bridge);

/* Binds the exact server-issued Xiaozhi transport session to a restricted
 * MEMBER runtime. The ID is bounded and printable; a new valid ID replaces
 * the previous Xiaozhi binding without touching the LAN/WeChat runtime. */
bool companion_s3_espclaw_target_bridge_set_xiaozhi_session(
    companion_s3_espclaw_target_bridge_t *bridge, const char *server_session_id,
    uint32_t started_ms);

void companion_s3_espclaw_target_bridge_clear_xiaozhi_session(
    companion_s3_espclaw_target_bridge_t *bridge);

bool companion_s3_espclaw_target_bridge_xiaozhi_session_matches(
    const companion_s3_espclaw_target_bridge_t *bridge, const char *server_session_id);

/* One accepted Xiaozhi tool call may wait for one correlated U5 safety
 * decision. The record is fixed-memory and belongs to the exact current
 * WebSocket server session; a close, replacement, mismatch, or second consume
 * fails closed. */
bool companion_s3_espclaw_target_bridge_record_xiaozhi_pending(
    companion_s3_espclaw_target_bridge_t *bridge, const char *server_session_id,
    uint32_t request_id);
bool companion_s3_espclaw_target_bridge_record_xiaozhi_pending_mapped(
    companion_s3_espclaw_target_bridge_t *bridge, const char *server_session_id,
    uint32_t mcp_request_id, uint32_t *transport_request_id);
bool companion_s3_espclaw_target_bridge_consume_xiaozhi_pending(
    companion_s3_espclaw_target_bridge_t *bridge, const char *server_session_id,
    uint32_t request_id);
bool companion_s3_espclaw_target_bridge_peek_xiaozhi_pending(
    const companion_s3_espclaw_target_bridge_t *bridge, const char *server_session_id,
    uint32_t *request_id);
bool companion_s3_espclaw_target_bridge_peek_xiaozhi_pending_mapped(
    const companion_s3_espclaw_target_bridge_t *bridge, const char *server_session_id,
    uint32_t *transport_request_id, uint32_t *mcp_request_id);

companion_s3_espclaw_target_result_t
companion_s3_espclaw_target_bridge_submit(companion_s3_espclaw_target_bridge_t *bridge,
                                          const companion_s3_espclaw_skill_request_t *request);

/* Submits an MCP skill only when the caller presents the exact currently
 * bound Xiaozhi server session. The runtime is always MEMBER and has no
 * administrator photo grant. */
companion_s3_espclaw_target_result_t companion_s3_espclaw_target_bridge_submit_xiaozhi(
    companion_s3_espclaw_target_bridge_t *bridge, const char *server_session_id,
    companion_s3_espclaw_skill_t skill, uint32_t request_id, uint32_t now_ms, bool capture_allowed,
    companion_intent_t intent);

/* Binds one high-level service owner (status, environment, profile/affect,
 * perception, audio, UI, storage, network, local/online AI, events, timers,
 * games or OTA). Passing NULL unbinds it. Physical intent is intentionally
 * excluded and remains owned by the U5 handoff. */
bool companion_s3_espclaw_target_bridge_bind_extension_capability(
    companion_s3_espclaw_target_bridge_t *bridge, uint32_t capability,
    companion_s3_espclaw_extension_owner_fn owner, void *owner_context);

companion_s3_espclaw_extension_reason_t companion_s3_espclaw_target_bridge_install_extension(
    companion_s3_espclaw_target_bridge_t *bridge,
    const companion_s3_espclaw_extension_manifest_t *manifest);

companion_s3_espclaw_extension_reason_t companion_s3_espclaw_target_bridge_set_extension_enabled(
    companion_s3_espclaw_target_bridge_t *bridge, uint32_t extension_id, bool enabled);

companion_s3_espclaw_extension_reason_t
companion_s3_espclaw_target_bridge_revoke_extension(companion_s3_espclaw_target_bridge_t *bridge,
                                                    uint32_t extension_id);

companion_s3_espclaw_extension_result_t companion_s3_espclaw_target_bridge_submit_extension(
    companion_s3_espclaw_target_bridge_t *bridge,
    const companion_s3_espclaw_extension_request_t *request);

/* Submits a request already authenticated by the target-owned LAN session
 * boundary. The action is mapped to the allow-listed ESP-Claw skill; text
 * remains provider-only and direct operations remain rejected by the shared
 * dispatcher. */
companion_s3_espclaw_target_result_t companion_s3_espclaw_target_bridge_submit_pwa(
    companion_s3_espclaw_target_bridge_t *bridge, companion_s3_remote_action_t action,
    companion_role_t role, uint32_t session_id, uint32_t request_id, uint32_t now_ms,
    bool capture_allowed, companion_intent_t intent);

companion_s3_espclaw_target_result_t
companion_s3_espclaw_target_bridge_submit_wechat(companion_s3_espclaw_target_bridge_t *bridge,
                                                 const companion_s3_wechat_message_view_t *message);

#endif
