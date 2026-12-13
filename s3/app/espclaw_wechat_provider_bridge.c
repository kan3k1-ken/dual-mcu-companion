#include "espclaw_wechat_provider_bridge.h"

#include <string.h>

#define COMPANION_S3_ESPCLAW_BRIDGE_MAX_OUTPUT_TOKENS (256U)
#define COMPANION_S3_ESPCLAW_BRIDGE_DEADLINE_MS (30000U)

static uint32_t next_request_id(companion_s3_espclaw_provider_bridge_t *bridge) {
    ++bridge->next_request_id;
    if (bridge->next_request_id == 0U) {
        bridge->next_request_id = 1U;
    }
    return bridge->next_request_id;
}

static bool copy_string(char *destination, size_t capacity, const char *source) {
    const size_t length = source == NULL ? 0U : strnlen(source, capacity);

    if (destination == NULL || source == NULL || length == 0U || length >= capacity) {
        return false;
    }
    (void)memcpy(destination, source, length + 1U);
    return true;
}

bool companion_s3_espclaw_provider_bridge_init(companion_s3_espclaw_provider_bridge_t *bridge,
                                               const companion_s3_espclaw_bridge_config_t *config) {
    if (bridge == NULL || config == NULL || config->submit == NULL || config->take_reply == NULL ||
        config->send_text == NULL || config->context == NULL || config->session_id == 0U) {
        return false;
    }
    (void)memset(bridge, 0, sizeof(*bridge));
    bridge->config = *config;
    bridge->next_request_id = 0U;
    bridge->initialized = true;
    return true;
}

bool companion_s3_espclaw_provider_bridge_receive(
    companion_s3_espclaw_provider_bridge_t *bridge,
    const companion_s3_espclaw_wechat_message_t *message) {
    companion_s3_online_ai_runtime_request_t request;
    size_t text_bytes;
    uint32_t request_id;

    if (bridge == NULL || message == NULL || !bridge->initialized || bridge->pending) {
        return false;
    }
    text_bytes = strnlen(message->text, sizeof(message->text));
    if (text_bytes == 0U || text_bytes > COMPANION_S3_ONLINE_AI_PROMPT_BYTES_MAX ||
        message->text[text_bytes] != '\0' ||
        !copy_string(bridge->pending_chat_id, sizeof(bridge->pending_chat_id), message->chat_id) ||
        !copy_string(bridge->pending_context_token, sizeof(bridge->pending_context_token),
                     message->context_token)) {
        return false;
    }
    request_id = next_request_id(bridge);
    request = (companion_s3_online_ai_runtime_request_t){
        .request_id = request_id,
        .session_id = bridge->config.session_id,
        .authenticated = true,
        .network_online = true,
        .prompt_bytes = (uint16_t)text_bytes,
        .max_output_tokens = COMPANION_S3_ESPCLAW_BRIDGE_MAX_OUTPUT_TOKENS,
        .deadline_ms = COMPANION_S3_ESPCLAW_BRIDGE_DEADLINE_MS,
    };
    (void)memcpy(request.prompt, message->text, text_bytes + 1U);
    if (!bridge->config.submit(bridge->config.context, &request)) {
        (void)memset(bridge->pending_chat_id, 0, sizeof(bridge->pending_chat_id));
        (void)memset(bridge->pending_context_token, 0, sizeof(bridge->pending_context_token));
        return false;
    }
    bridge->pending_request_id = request_id;
    bridge->pending = true;
    return true;
}

bool companion_s3_espclaw_provider_bridge_step(companion_s3_espclaw_provider_bridge_t *bridge) {
    companion_s3_online_ai_runtime_reply_t reply;

    if (bridge == NULL || !bridge->initialized) {
        return false;
    }
    if (!bridge->pending) {
        return true;
    }
    (void)memset(&reply, 0, sizeof(reply));
    if (!bridge->config.take_reply(bridge->config.context, bridge->config.session_id,
                                   bridge->pending_request_id, &reply)) {
        return true;
    }
    if (!reply.valid || reply.text_bytes == 0U ||
        reply.text_bytes > COMPANION_S3_ONLINE_AI_REPLY_BYTES_MAX ||
        reply.text[reply.text_bytes] != '\0' ||
        !bridge->config.send_text(bridge->config.context, bridge->pending_chat_id,
                                  bridge->pending_context_token, reply.text)) {
        return false;
    }
    bridge->pending = false;
    bridge->pending_request_id = 0U;
    (void)memset(bridge->pending_chat_id, 0, sizeof(bridge->pending_chat_id));
    (void)memset(bridge->pending_context_token, 0, sizeof(bridge->pending_context_token));
    return true;
}

bool companion_s3_espclaw_provider_bridge_busy(
    const companion_s3_espclaw_provider_bridge_t *bridge) {
    return bridge != NULL && bridge->initialized && bridge->pending;
}
