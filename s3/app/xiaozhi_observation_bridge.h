#ifndef COMPANION_S3_XIAOZHI_OBSERVATION_BRIDGE_H
#define COMPANION_S3_XIAOZHI_OBSERVATION_BRIDGE_H

#include "perception_observation_gateway.h"
#include "xiaozhi_websocket_session.h"

#include <stdbool.h>
#include <stdint.h>

#define COMPANION_S3_XIAOZHI_OBSERVATION_QUEUE_CAPACITY (4U)

typedef struct {
    companion_s3_perception_observation_t pending[COMPANION_S3_XIAOZHI_OBSERVATION_QUEUE_CAPACITY];
    uint32_t next_event_id;
    uint8_t head;
    uint8_t count;
} companion_s3_xiaozhi_observation_bridge_t;

/**
 * Owner: the S3 Xiaozhi interaction main-loop handoff. The bridge copies no
 * transcript, provider reply, identifier, credential, profile key, or action
 * into its bounded queue. It represents only a current authenticated text
 * interaction as anonymous non-actuating TEXT_CONTEXT metadata. Call context:
 * one target task or host test; not ISR-safe and not synchronized internally.
 */
void companion_s3_xiaozhi_observation_bridge_init(
    companion_s3_xiaozhi_observation_bridge_t *bridge);

/**
 * Accepts only bounded STT and LLM text events from an authenticated Xiaozhi
 * session. A full queue rejects the new fact without changing queued order or
 * event IDs. This performs no UART, profile lookup, authorization grant,
 * allocation, blocking, or action I/O.
 */
bool companion_s3_xiaozhi_observation_bridge_enqueue(
    companion_s3_xiaozhi_observation_bridge_t *bridge,
    const companion_s3_xiaozhi_server_event_t *event, uint32_t observed_at_ms);

/**
 * Transfers one caller-owned observation in FIFO order. The emitted metadata
 * contains a zero profile field and both authority claims cleared, so U5 must
 * independently decide whether it can associate it with any profile.
 */
bool companion_s3_xiaozhi_observation_bridge_take(
    companion_s3_xiaozhi_observation_bridge_t *bridge,
    companion_s3_perception_observation_t *observation);

#endif
