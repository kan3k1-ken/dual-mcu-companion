#ifndef COMPANION_S3_ONLINE_AI_RUNTIME_H
#define COMPANION_S3_ONLINE_AI_RUNTIME_H

#include "ai_session.h"

#include <stdbool.h>
#include <stdint.h>

#define COMPANION_S3_ONLINE_AI_RUNTIME_QUEUE_CAPACITY 2U

typedef enum {
    COMPANION_S3_ONLINE_AI_RUNTIME_OK = 0,
    COMPANION_S3_ONLINE_AI_RUNTIME_INVALID_INPUT,
    COMPANION_S3_ONLINE_AI_RUNTIME_AUTH_REQUIRED,
    COMPANION_S3_ONLINE_AI_RUNTIME_OFFLINE,
    COMPANION_S3_ONLINE_AI_RUNTIME_QUEUE_FULL,
    COMPANION_S3_ONLINE_AI_RUNTIME_DUPLICATE_REQUEST,
    COMPANION_S3_ONLINE_AI_RUNTIME_PROVIDER_REJECTED,
    COMPANION_S3_ONLINE_AI_RUNTIME_U5_REJECTED,
    COMPANION_S3_ONLINE_AI_RUNTIME_COUNT
} companion_s3_online_ai_runtime_reason_t;

typedef struct {
    uint32_t request_id;
    /* Server-issued LAN session that owns this turn and its reply. This is
     * copied through the async service; a request ID is never sufficient
     * authority to retrieve another session's conversation. */
    uint32_t session_id;
    bool authenticated;
    bool network_online;
    uint16_t prompt_bytes;
    char prompt[COMPANION_S3_ONLINE_AI_PROMPT_BYTES_MAX + 1U];
    uint16_t max_output_tokens;
    uint32_t deadline_ms;
} companion_s3_online_ai_runtime_request_t;

typedef struct {
    bool valid;
    bool accepted;
    bool u5_intent_emitted;
    companion_s3_online_ai_runtime_reason_t reason;
    uint32_t request_id;
    uint32_t session_id;
    uint16_t text_bytes;
    char text[COMPANION_S3_ONLINE_AI_REPLY_BYTES_MAX + 1U];
} companion_s3_online_ai_runtime_reply_t;

typedef struct {
    companion_s3_ai_session_t *session;
    companion_s3_online_ai_runtime_request_t queue[COMPANION_S3_ONLINE_AI_RUNTIME_QUEUE_CAPACITY];
    uint8_t head;
    uint8_t pending_count;
    /* A provider reply which emitted a high-level U5 intent remains private
     * until the matching U5 safety decision completes it. */
    companion_s3_online_ai_runtime_reply_t pending_u5_reply;
    companion_s3_online_ai_runtime_reply_t completed_reply;
    bool initialized;
} companion_s3_online_ai_runtime_t;

/* The owning target task serializes calls. This layer contains no network,
 * storage, queue primitive, allocation, or direct UART access: the AI session
 * performs its only permitted U5 handoff through its injected intent sink. */
bool companion_s3_online_ai_runtime_init(companion_s3_online_ai_runtime_t *runtime,
                                         companion_s3_ai_session_t *session);

/* Copies an authenticated online turn into a bounded FIFO. A duplicated active
 * request ID is rejected so a browser retry cannot create two U5 actions. */
companion_s3_online_ai_runtime_reason_t
companion_s3_online_ai_runtime_enqueue(companion_s3_online_ai_runtime_t *runtime,
                                       const companion_s3_online_ai_runtime_request_t *request);

/* Processes one queued request. A provider or U5 rejection is reported as a
 * terminal completed reply and cannot be retried implicitly by this layer. */
bool companion_s3_online_ai_runtime_step(companion_s3_online_ai_runtime_t *runtime);

/* Completes exactly the waiting provider turn after S3 has correlated a
 * CRC-validated U5 decision. The caller owns request/sequence correlation;
 * this layer preserves only the request's authenticated session binding. */
bool companion_s3_online_ai_runtime_resolve_u5_decision(companion_s3_online_ai_runtime_t *runtime,
                                                        uint32_t request_id, bool accepted);

/* Returns and consumes the terminal result for exactly one request ID. */
bool companion_s3_online_ai_runtime_take_reply(companion_s3_online_ai_runtime_t *runtime,
                                               uint32_t request_id,
                                               companion_s3_online_ai_runtime_reply_t *reply);

#endif
