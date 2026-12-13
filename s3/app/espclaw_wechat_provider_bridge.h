#ifndef COMPANION_S3_ESPCLAW_WECHAT_PROVIDER_BRIDGE_H
#define COMPANION_S3_ESPCLAW_WECHAT_PROVIDER_BRIDGE_H

#include "espclaw_wechat_protocol.h"
#include "online_ai_runtime.h"

#include <stdbool.h>
#include <stdint.h>

typedef bool (*companion_s3_espclaw_bridge_submit_fn)(
    void *context, const companion_s3_online_ai_runtime_request_t *request);
typedef bool (*companion_s3_espclaw_bridge_take_reply_fn)(
    void *context, uint32_t session_id, uint32_t request_id,
    companion_s3_online_ai_runtime_reply_t *reply);
typedef bool (*companion_s3_espclaw_bridge_send_text_fn)(void *context, const char *chat_id,
                                                         const char *context_token,
                                                         const char *text);

typedef struct {
    void *context;
    companion_s3_espclaw_bridge_submit_fn submit;
    companion_s3_espclaw_bridge_take_reply_fn take_reply;
    companion_s3_espclaw_bridge_send_text_fn send_text;
    uint32_t session_id;
} companion_s3_espclaw_bridge_config_t;

typedef struct {
    companion_s3_espclaw_bridge_config_t config;
    uint32_t next_request_id;
    uint32_t pending_request_id;
    char pending_chat_id[COMPANION_S3_ESPCLAW_WECHAT_ID_CAPACITY];
    char pending_context_token[COMPANION_S3_ESPCLAW_WECHAT_CURSOR_CAPACITY];
    bool pending;
    bool initialized;
} companion_s3_espclaw_provider_bridge_t;

bool companion_s3_espclaw_provider_bridge_init(companion_s3_espclaw_provider_bridge_t *bridge,
                                               const companion_s3_espclaw_bridge_config_t *config);

/* Called only after the official target has authenticated and bounded the
 * message. The text is forwarded unchanged to the configured provider. */
bool companion_s3_espclaw_provider_bridge_receive(
    companion_s3_espclaw_provider_bridge_t *bridge,
    const companion_s3_espclaw_wechat_message_t *message);

/* Polls one provider result and sends it through the official Claw reply
 * callback while preserving chat/context correlation. */
bool companion_s3_espclaw_provider_bridge_step(companion_s3_espclaw_provider_bridge_t *bridge);

bool companion_s3_espclaw_provider_bridge_busy(
    const companion_s3_espclaw_provider_bridge_t *bridge);

#endif
