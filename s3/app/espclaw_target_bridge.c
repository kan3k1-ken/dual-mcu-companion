#include "espclaw_target_bridge.h"

#include "intent_gateway.h"

#include <stddef.h>
#include <string.h>

#define COMPANION_S3_ESPCLAW_INTENT_LIFETIME_MS (5000U)
#define COMPANION_S3_XIAOZHI_INTERNAL_REQUEST_ID_MIN (0x40000000U)
#define COMPANION_S3_XIAOZHI_INTERNAL_REQUEST_ID_MAX (0x7FFFFFFFU)

static companion_s3_espclaw_target_result_t rejected(companion_s3_espclaw_agent_reason_t reason) {
    return (companion_s3_espclaw_target_result_t){
        .accepted = false,
        .agent =
            {
                .accepted = false,
                .reason = reason,
                .skill = {.accepted = false, .reason = COMPANION_S3_ESPCLAW_SKILL_INVALID_INPUT},
            },
    };
}

static uint32_t next_sequence(companion_s3_espclaw_target_bridge_t *bridge) {
    bridge->next_sequence++;
    if (bridge->next_sequence == 0U) {
        bridge->next_sequence = 1U;
    }
    return bridge->next_sequence;
}

static uint32_t next_xiaozhi_session_id(companion_s3_espclaw_target_bridge_t *bridge) {
    bridge->next_xiaozhi_session_id++;
    if (bridge->next_xiaozhi_session_id == 0U) {
        bridge->next_xiaozhi_session_id = 1U;
    }
    return bridge->next_xiaozhi_session_id;
}

static uint32_t next_xiaozhi_request_id(companion_s3_espclaw_target_bridge_t *bridge) {
    if (bridge->next_xiaozhi_request_id < COMPANION_S3_XIAOZHI_INTERNAL_REQUEST_ID_MIN ||
        bridge->next_xiaozhi_request_id >= COMPANION_S3_XIAOZHI_INTERNAL_REQUEST_ID_MAX) {
        bridge->next_xiaozhi_request_id = COMPANION_S3_XIAOZHI_INTERNAL_REQUEST_ID_MIN;
    } else {
        ++bridge->next_xiaozhi_request_id;
    }
    return bridge->next_xiaozhi_request_id;
}

static bool copy_xiaozhi_session_id(char *destination, size_t capacity,
                                    const char *server_session_id) {
    size_t length = 0U;

    if (destination == NULL || server_session_id == NULL || capacity == 0U) {
        return false;
    }
    while (length < capacity && server_session_id[length] != '\0') {
        const unsigned char character = (unsigned char)server_session_id[length];

        if (character < 0x20U || character == 0x7FU) {
            return false;
        }
        ++length;
    }
    if (length == 0U || length >= capacity) {
        return false;
    }
    (void)memcpy(destination, server_session_id, length);
    destination[length] = '\0';
    return true;
}

static bool handoff(void *context, const companion_s3_agent_request_t *request,
                    uint32_t request_id) {
    companion_s3_espclaw_target_bridge_t *bridge = context;
    uint8_t frame[COMPANION_UART_INTENT_FRAME_SIZE];
    size_t frame_length;
    uint32_t sequence;

    if (bridge == NULL || request == NULL || !bridge->initialized || bridge->sink == NULL ||
        request_id == 0U || request->intent < COMPANION_INTENT_STOP ||
        request->intent >= COMPANION_INTENT_COUNT) {
        return false;
    }
    sequence = next_sequence(bridge);
    frame_length = companion_s3_intent_gateway_encode(
        request->intent, sequence, bridge->request_now_ms + COMPANION_S3_ESPCLAW_INTENT_LIFETIME_MS,
        request_id, frame, sizeof(frame));
    return frame_length == sizeof(frame) &&
           bridge->sink(bridge->sink_context, frame, frame_length, request_id);
}

bool companion_s3_espclaw_target_bridge_init(companion_s3_espclaw_target_bridge_t *bridge,
                                             companion_s3_espclaw_target_frame_sink_fn sink,
                                             void *sink_context) {
    if (bridge == NULL || sink == NULL) {
        return false;
    }
    (void)memset(bridge, 0, sizeof(*bridge));
    bridge->sink = sink;
    bridge->sink_context = sink_context;
    if (!companion_s3_espclaw_extension_router_init(&bridge->extension_router) ||
        !companion_s3_espclaw_agent_runtime_init(&bridge->agent, handoff, bridge) ||
        !companion_s3_espclaw_agent_runtime_init(&bridge->xiaozhi_agent, handoff, bridge) ||
        !companion_s3_espclaw_agent_runtime_bind_extension_owner(
            &bridge->agent, companion_s3_espclaw_extension_router_dispatch,
            &bridge->extension_router)) {
        (void)memset(bridge, 0, sizeof(*bridge));
        return false;
    }
    bridge->initialized = true;
    return bridge->initialized;
}

bool companion_s3_espclaw_target_bridge_set_session(companion_s3_espclaw_target_bridge_t *bridge,
                                                    companion_role_t role, uint32_t session_id,
                                                    uint32_t started_ms,
                                                    bool temporary_photo_granted) {
    return bridge != NULL && bridge->initialized &&
           companion_s3_espclaw_agent_runtime_set_session(&bridge->agent, role, session_id,
                                                          started_ms, temporary_photo_granted);
}

void companion_s3_espclaw_target_bridge_clear_session(
    companion_s3_espclaw_target_bridge_t *bridge) {
    if (bridge != NULL && bridge->initialized) {
        companion_s3_espclaw_agent_runtime_clear_session(&bridge->agent);
    }
}

bool companion_s3_espclaw_target_bridge_set_xiaozhi_session(
    companion_s3_espclaw_target_bridge_t *bridge, const char *server_session_id,
    uint32_t started_ms) {
    char copied_session_id[COMPANION_S3_XIAOZHI_SERVER_SESSION_ID_MAX + 1U];
    uint32_t numeric_session_id;

    if (bridge == NULL || !bridge->initialized ||
        !copy_xiaozhi_session_id(copied_session_id, sizeof(copied_session_id), server_session_id)) {
        return false;
    }
    numeric_session_id = next_xiaozhi_session_id(bridge);
    if (!companion_s3_espclaw_agent_runtime_set_session(
            &bridge->xiaozhi_agent, COMPANION_ROLE_MEMBER, numeric_session_id, started_ms, false)) {
        return false;
    }
    bridge->xiaozhi_pending_request_id = 0U;
    bridge->xiaozhi_pending_mcp_request_id = 0U;
    (void)memcpy(bridge->xiaozhi_server_session_id, copied_session_id,
                 sizeof(bridge->xiaozhi_server_session_id));
    return true;
}

void companion_s3_espclaw_target_bridge_clear_xiaozhi_session(
    companion_s3_espclaw_target_bridge_t *bridge) {
    if (bridge != NULL && bridge->initialized) {
        companion_s3_espclaw_agent_runtime_clear_session(&bridge->xiaozhi_agent);
        bridge->xiaozhi_server_session_id[0] = '\0';
        bridge->xiaozhi_pending_request_id = 0U;
        bridge->xiaozhi_pending_mcp_request_id = 0U;
    }
}

bool companion_s3_espclaw_target_bridge_xiaozhi_session_matches(
    const companion_s3_espclaw_target_bridge_t *bridge, const char *server_session_id) {
    return bridge != NULL && bridge->initialized && server_session_id != NULL &&
           bridge->xiaozhi_server_session_id[0] != '\0' &&
           bridge->xiaozhi_agent.policy.authenticated &&
           bridge->xiaozhi_agent.policy.session_id != 0U &&
           strcmp(bridge->xiaozhi_server_session_id, server_session_id) == 0;
}

bool companion_s3_espclaw_target_bridge_record_xiaozhi_pending(
    companion_s3_espclaw_target_bridge_t *bridge, const char *server_session_id,
    uint32_t request_id) {
    if (bridge == NULL || request_id == 0U) {
        return false;
    }
    if (bridge->xiaozhi_pending_request_id != 0U ||
        !companion_s3_espclaw_target_bridge_xiaozhi_session_matches(bridge, server_session_id)) {
        return false;
    }
    bridge->xiaozhi_pending_request_id = request_id;
    bridge->xiaozhi_pending_mcp_request_id = request_id;
    return true;
}

bool companion_s3_espclaw_target_bridge_record_xiaozhi_pending_mapped(
    companion_s3_espclaw_target_bridge_t *bridge, const char *server_session_id,
    uint32_t mcp_request_id, uint32_t *transport_request_id) {
    uint32_t generated_request_id;

    if (bridge == NULL || transport_request_id == NULL || mcp_request_id == 0U ||
        bridge->xiaozhi_pending_request_id != 0U ||
        !companion_s3_espclaw_target_bridge_xiaozhi_session_matches(bridge, server_session_id)) {
        return false;
    }
    generated_request_id = next_xiaozhi_request_id(bridge);
    bridge->xiaozhi_pending_request_id = generated_request_id;
    bridge->xiaozhi_pending_mcp_request_id = mcp_request_id;
    *transport_request_id = generated_request_id;
    return true;
}

bool companion_s3_espclaw_target_bridge_consume_xiaozhi_pending(
    companion_s3_espclaw_target_bridge_t *bridge, const char *server_session_id,
    uint32_t request_id) {
    if (bridge == NULL || request_id == 0U || bridge->xiaozhi_pending_request_id == 0U ||
        !companion_s3_espclaw_target_bridge_xiaozhi_session_matches(bridge, server_session_id)) {
        return false;
    }
    if (bridge->xiaozhi_pending_request_id != request_id ||
        !companion_s3_espclaw_target_bridge_xiaozhi_session_matches(bridge, server_session_id)) {
        return false;
    }
    bridge->xiaozhi_pending_request_id = 0U;
    bridge->xiaozhi_pending_mcp_request_id = 0U;
    return true;
}

bool companion_s3_espclaw_target_bridge_peek_xiaozhi_pending(
    const companion_s3_espclaw_target_bridge_t *bridge, const char *server_session_id,
    uint32_t *request_id) {
    return companion_s3_espclaw_target_bridge_peek_xiaozhi_pending_mapped(bridge, server_session_id,
                                                                          request_id, NULL);
}

bool companion_s3_espclaw_target_bridge_peek_xiaozhi_pending_mapped(
    const companion_s3_espclaw_target_bridge_t *bridge, const char *server_session_id,
    uint32_t *transport_request_id, uint32_t *mcp_request_id) {
    if (transport_request_id != NULL) {
        *transport_request_id = 0U;
    }
    if (mcp_request_id != NULL) {
        *mcp_request_id = 0U;
    }
    if (bridge == NULL || transport_request_id == NULL ||
        bridge->xiaozhi_pending_request_id == 0U || bridge->xiaozhi_pending_mcp_request_id == 0U ||
        !companion_s3_espclaw_target_bridge_xiaozhi_session_matches(bridge, server_session_id)) {
        return false;
    }
    *transport_request_id = bridge->xiaozhi_pending_request_id;
    if (mcp_request_id != NULL) {
        *mcp_request_id = bridge->xiaozhi_pending_mcp_request_id;
    }
    return true;
}

companion_s3_espclaw_target_result_t
companion_s3_espclaw_target_bridge_submit(companion_s3_espclaw_target_bridge_t *bridge,
                                          const companion_s3_espclaw_skill_request_t *request) {
    companion_s3_espclaw_target_result_t result;

    if (bridge == NULL || request == NULL || !bridge->initialized) {
        return rejected(COMPANION_S3_ESPCLAW_AGENT_INVALID_ARGUMENT);
    }
    bridge->request_now_ms = request->now_ms;
    result.agent = companion_s3_espclaw_agent_runtime_execute(&bridge->agent, request);
    result.accepted = result.agent.accepted;
    return result;
}

companion_s3_espclaw_target_result_t companion_s3_espclaw_target_bridge_submit_xiaozhi(
    companion_s3_espclaw_target_bridge_t *bridge, const char *server_session_id,
    companion_s3_espclaw_skill_t skill, uint32_t request_id, uint32_t now_ms, bool capture_allowed,
    companion_intent_t intent) {
    companion_s3_espclaw_skill_request_t request;
    companion_s3_espclaw_target_result_t result;

    if (bridge == NULL || !bridge->initialized ||
        !companion_s3_espclaw_target_bridge_xiaozhi_session_matches(bridge, server_session_id)) {
        return rejected(COMPANION_S3_ESPCLAW_AGENT_SESSION_REQUIRED);
    }
    request = (companion_s3_espclaw_skill_request_t){
        .channel = COMPANION_S3_REMOTE_CHANNEL_XIAOZHI,
        .skill = skill,
        .role = COMPANION_ROLE_MEMBER,
        .authenticated = true,
        .session_id = bridge->xiaozhi_agent.policy.session_id,
        .request_id = request_id,
        .now_ms = now_ms,
        .capture_allowed = capture_allowed,
        .intent = intent,
    };
    bridge->request_now_ms = now_ms;
    result.agent = companion_s3_espclaw_agent_runtime_execute(&bridge->xiaozhi_agent, &request);
    result.accepted = result.agent.accepted;
    return result;
}

bool companion_s3_espclaw_target_bridge_bind_extension_capability(
    companion_s3_espclaw_target_bridge_t *bridge, uint32_t capability,
    companion_s3_espclaw_extension_owner_fn owner, void *owner_context) {
    return bridge != NULL && bridge->initialized &&
           companion_s3_espclaw_extension_router_bind(&bridge->extension_router, capability, owner,
                                                      owner_context);
}

companion_s3_espclaw_extension_reason_t companion_s3_espclaw_target_bridge_install_extension(
    companion_s3_espclaw_target_bridge_t *bridge,
    const companion_s3_espclaw_extension_manifest_t *manifest) {
    if (bridge == NULL || manifest == NULL) {
        return COMPANION_S3_ESPCLAW_EXTENSION_INVALID_ARGUMENT;
    }
    if (!bridge->initialized) {
        return COMPANION_S3_ESPCLAW_EXTENSION_NOT_INITIALIZED;
    }
    return companion_s3_espclaw_agent_runtime_install_extension(&bridge->agent, manifest);
}

companion_s3_espclaw_extension_reason_t companion_s3_espclaw_target_bridge_set_extension_enabled(
    companion_s3_espclaw_target_bridge_t *bridge, uint32_t extension_id, bool enabled) {
    if (bridge == NULL || extension_id == 0U) {
        return COMPANION_S3_ESPCLAW_EXTENSION_INVALID_ARGUMENT;
    }
    if (!bridge->initialized) {
        return COMPANION_S3_ESPCLAW_EXTENSION_NOT_INITIALIZED;
    }
    return companion_s3_espclaw_agent_runtime_set_extension_enabled(&bridge->agent, extension_id,
                                                                    enabled);
}

companion_s3_espclaw_extension_reason_t
companion_s3_espclaw_target_bridge_revoke_extension(companion_s3_espclaw_target_bridge_t *bridge,
                                                    uint32_t extension_id) {
    if (bridge == NULL || extension_id == 0U) {
        return COMPANION_S3_ESPCLAW_EXTENSION_INVALID_ARGUMENT;
    }
    if (!bridge->initialized) {
        return COMPANION_S3_ESPCLAW_EXTENSION_NOT_INITIALIZED;
    }
    return companion_s3_espclaw_agent_runtime_revoke_extension(&bridge->agent, extension_id);
}

companion_s3_espclaw_extension_result_t companion_s3_espclaw_target_bridge_submit_extension(
    companion_s3_espclaw_target_bridge_t *bridge,
    const companion_s3_espclaw_extension_request_t *request) {
    if (bridge == NULL || request == NULL) {
        return (companion_s3_espclaw_extension_result_t){
            .accepted = false,
            .reason = COMPANION_S3_ESPCLAW_EXTENSION_INVALID_ARGUMENT,
        };
    }
    if (!bridge->initialized) {
        return (companion_s3_espclaw_extension_result_t){
            .accepted = false,
            .reason = COMPANION_S3_ESPCLAW_EXTENSION_NOT_INITIALIZED,
        };
    }
    bridge->request_now_ms = request->now_ms;
    return companion_s3_espclaw_agent_runtime_execute_extension(&bridge->agent, request);
}

static bool action_to_skill(companion_s3_remote_action_t action,
                            companion_s3_espclaw_skill_t *skill);

companion_s3_espclaw_target_result_t companion_s3_espclaw_target_bridge_submit_pwa(
    companion_s3_espclaw_target_bridge_t *bridge, companion_s3_remote_action_t action,
    companion_role_t role, uint32_t session_id, uint32_t request_id, uint32_t now_ms,
    bool capture_allowed, companion_intent_t intent) {
    companion_s3_espclaw_skill_t skill;

    if (bridge == NULL || !action_to_skill(action, &skill)) {
        return rejected(COMPANION_S3_ESPCLAW_AGENT_INVALID_ARGUMENT);
    }
    return companion_s3_espclaw_target_bridge_submit(
        bridge, &(const companion_s3_espclaw_skill_request_t){
                    .channel = COMPANION_S3_REMOTE_CHANNEL_LAN_PWA,
                    .skill = skill,
                    .role = role,
                    .authenticated = true,
                    .session_id = session_id,
                    .request_id = request_id,
                    .now_ms = now_ms,
                    .capture_allowed = capture_allowed,
                    .intent = intent,
                });
}

static bool action_to_skill(companion_s3_remote_action_t action,
                            companion_s3_espclaw_skill_t *skill) {
    if (skill == NULL) {
        return false;
    }
    switch (action) {
    case COMPANION_S3_REMOTE_ACTION_STATUS:
        *skill = COMPANION_S3_ESPCLAW_SKILL_STATUS;
        return true;
    case COMPANION_S3_REMOTE_ACTION_ENVIRONMENT:
        *skill = COMPANION_S3_ESPCLAW_SKILL_ENVIRONMENT;
        return true;
    case COMPANION_S3_REMOTE_ACTION_TEXT_REQUEST:
        *skill = COMPANION_S3_ESPCLAW_SKILL_TEXT;
        return true;
    case COMPANION_S3_REMOTE_ACTION_CURRENT_PHOTO:
        *skill = COMPANION_S3_ESPCLAW_SKILL_CURRENT_PHOTO;
        return true;
    case COMPANION_S3_REMOTE_ACTION_SPEAK:
        *skill = COMPANION_S3_ESPCLAW_SKILL_SPEAK;
        return true;
    case COMPANION_S3_REMOTE_ACTION_INTENT:
        *skill = COMPANION_S3_ESPCLAW_SKILL_HIGH_LEVEL_INTENT;
        return true;
    case COMPANION_S3_REMOTE_ACTION_COUNT:
    default:
        return false;
    }
}

companion_s3_espclaw_target_result_t companion_s3_espclaw_target_bridge_submit_wechat(
    companion_s3_espclaw_target_bridge_t *bridge,
    const companion_s3_wechat_message_view_t *message) {
    companion_s3_remote_policy_state_t probe;
    companion_s3_wechat_entry_result_t admitted;
    companion_s3_espclaw_skill_request_t request;
    companion_s3_espclaw_skill_t skill;

    if (bridge == NULL || message == NULL || !bridge->initialized ||
        !action_to_skill(message->action, &skill)) {
        return rejected(COMPANION_S3_ESPCLAW_AGENT_INVALID_ARGUMENT);
    }
    /* Probe on a copy so the shared runtime remains the single committing
     * policy owner. This validates signature, sender, role, session and any
     * channel-specific replay/photo rule before Agent execution. */
    probe = bridge->agent.policy;
    admitted = companion_s3_wechat_entry_admit(&probe, message);
    if (!admitted.accepted) {
        return rejected(COMPANION_S3_ESPCLAW_AGENT_SKILL_REJECTED);
    }
    request = (companion_s3_espclaw_skill_request_t){
        .channel = COMPANION_S3_REMOTE_CHANNEL_WECHAT,
        .skill = skill,
        .role = message->role,
        .authenticated = true,
        .session_id = message->session_id,
        .request_id = message->request_id,
        .now_ms = message->now_ms,
        .capture_allowed = message->capture_allowed,
        .intent = message->intent,
    };
    return companion_s3_espclaw_target_bridge_submit(bridge, &request);
}
