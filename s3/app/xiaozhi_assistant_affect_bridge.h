#ifndef COMPANION_S3_XIAOZHI_ASSISTANT_AFFECT_BRIDGE_H
#define COMPANION_S3_XIAOZHI_ASSISTANT_AFFECT_BRIDGE_H

#include "uart_protocol.h"
#include "xiaozhi_websocket_session.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    companion_uart_assistant_affect_frame_t pending;
    uint32_t next_sequence;
    bool pending_valid;
} companion_s3_xiaozhi_assistant_affect_bridge_t;

void companion_s3_xiaozhi_assistant_affect_bridge_init(
    companion_s3_xiaozhi_assistant_affect_bridge_t *bridge);

/* Keeps only a bounded, identity-free assistant display state. A newer event
 * replaces an older unsent state; no transcript or profile data is retained. */
bool companion_s3_xiaozhi_assistant_affect_bridge_enqueue(
    companion_s3_xiaozhi_assistant_affect_bridge_t *bridge,
    const companion_s3_xiaozhi_server_event_t *event);

bool companion_s3_xiaozhi_assistant_affect_bridge_take(
    companion_s3_xiaozhi_assistant_affect_bridge_t *bridge,
    companion_uart_assistant_affect_frame_t *affect);

#endif
