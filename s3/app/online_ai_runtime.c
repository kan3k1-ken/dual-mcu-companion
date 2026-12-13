#include "online_ai_runtime.h"

#include <string.h>

static bool request_is_valid(const companion_s3_online_ai_runtime_request_t *request) {
    return request != NULL && request->request_id != 0U && request->session_id != 0U &&
           request->authenticated && request->network_online && request->prompt_bytes > 0U &&
           request->prompt_bytes <= COMPANION_S3_ONLINE_AI_PROMPT_BYTES_MAX &&
           request->prompt[request->prompt_bytes] == '\0' && request->max_output_tokens > 0U &&
           request->max_output_tokens <= 512U && request->deadline_ms > 0U;
}

static bool has_request_id(const companion_s3_online_ai_runtime_t *runtime, uint32_t request_id) {
    uint8_t offset;

    if (runtime == NULL) {
        return false;
    }
    if (runtime->completed_reply.valid && runtime->completed_reply.request_id == request_id) {
        return true;
    }
    if (runtime->pending_u5_reply.valid && runtime->pending_u5_reply.request_id == request_id) {
        return true;
    }
    for (offset = 0U; offset < runtime->pending_count; ++offset) {
        const uint8_t index =
            (uint8_t)((runtime->head + offset) % COMPANION_S3_ONLINE_AI_RUNTIME_QUEUE_CAPACITY);
        if (runtime->queue[index].request_id == request_id) {
            return true;
        }
    }
    return false;
}

static companion_s3_online_ai_runtime_reason_t
request_rejection(const companion_s3_online_ai_runtime_request_t *request) {
    if (request == NULL || request->request_id == 0U || request->session_id == 0U ||
        request->prompt_bytes == 0U ||
        request->prompt_bytes > COMPANION_S3_ONLINE_AI_PROMPT_BYTES_MAX ||
        request->prompt[request->prompt_bytes] != '\0' || request->max_output_tokens == 0U ||
        request->max_output_tokens > 512U || request->deadline_ms == 0U) {
        return COMPANION_S3_ONLINE_AI_RUNTIME_INVALID_INPUT;
    }
    if (!request->authenticated) {
        return COMPANION_S3_ONLINE_AI_RUNTIME_AUTH_REQUIRED;
    }
    if (!request->network_online) {
        return COMPANION_S3_ONLINE_AI_RUNTIME_OFFLINE;
    }
    return COMPANION_S3_ONLINE_AI_RUNTIME_OK;
}

bool companion_s3_online_ai_runtime_init(companion_s3_online_ai_runtime_t *runtime,
                                         companion_s3_ai_session_t *session) {
    if (runtime == NULL || session == NULL) {
        return false;
    }
    (void)memset(runtime, 0, sizeof(*runtime));
    runtime->session = session;
    runtime->initialized = true;
    return true;
}

companion_s3_online_ai_runtime_reason_t
companion_s3_online_ai_runtime_enqueue(companion_s3_online_ai_runtime_t *runtime,
                                       const companion_s3_online_ai_runtime_request_t *request) {
    companion_s3_online_ai_runtime_reason_t reason;
    uint8_t tail;

    if (runtime == NULL || !runtime->initialized || runtime->session == NULL) {
        return COMPANION_S3_ONLINE_AI_RUNTIME_INVALID_INPUT;
    }
    reason = request_rejection(request);
    if (reason != COMPANION_S3_ONLINE_AI_RUNTIME_OK || !request_is_valid(request)) {
        return reason == COMPANION_S3_ONLINE_AI_RUNTIME_OK
                   ? COMPANION_S3_ONLINE_AI_RUNTIME_INVALID_INPUT
                   : reason;
    }
    if (has_request_id(runtime, request->request_id)) {
        return COMPANION_S3_ONLINE_AI_RUNTIME_DUPLICATE_REQUEST;
    }
    if (runtime->pending_count >= COMPANION_S3_ONLINE_AI_RUNTIME_QUEUE_CAPACITY) {
        return COMPANION_S3_ONLINE_AI_RUNTIME_QUEUE_FULL;
    }
    tail = (uint8_t)((runtime->head + runtime->pending_count) %
                     COMPANION_S3_ONLINE_AI_RUNTIME_QUEUE_CAPACITY);
    runtime->queue[tail] = *request;
    ++runtime->pending_count;
    return COMPANION_S3_ONLINE_AI_RUNTIME_OK;
}

bool companion_s3_online_ai_runtime_step(companion_s3_online_ai_runtime_t *runtime) {
    companion_s3_online_ai_runtime_request_t request;
    companion_s3_online_ai_request_t provider_request;
    companion_s3_online_ai_reply_t provider_reply;
    companion_s3_ai_session_result_t result;

    if (runtime == NULL || !runtime->initialized || runtime->session == NULL ||
        runtime->pending_count == 0U) {
        return false;
    }
    request = runtime->queue[runtime->head];
    runtime->head = (uint8_t)((runtime->head + 1U) % COMPANION_S3_ONLINE_AI_RUNTIME_QUEUE_CAPACITY);
    --runtime->pending_count;
    runtime->completed_reply = (companion_s3_online_ai_runtime_reply_t){
        .valid = true,
        .accepted = false,
        .reason = COMPANION_S3_ONLINE_AI_RUNTIME_PROVIDER_REJECTED,
        .request_id = request.request_id,
        .session_id = request.session_id,
    };
    provider_request = (companion_s3_online_ai_request_t){
        .request_id = request.request_id,
        .network_online = request.network_online,
        .authenticated = request.authenticated,
        .prompt = request.prompt,
        .prompt_bytes = request.prompt_bytes,
        .max_output_tokens = request.max_output_tokens,
        .deadline_ms = request.deadline_ms,
    };
    result =
        companion_s3_ai_session_submit_online(runtime->session, &provider_request, &provider_reply);
    if (!result.reply_ready || !provider_reply.valid) {
        return true;
    }
    runtime->completed_reply.text_bytes = provider_reply.text_bytes;
    (void)memcpy(runtime->completed_reply.text, provider_reply.text,
                 (size_t)provider_reply.text_bytes + 1U);
    runtime->completed_reply.u5_intent_emitted = result.intent_emitted;
    if (!result.accepted) {
        runtime->completed_reply.reason = COMPANION_S3_ONLINE_AI_RUNTIME_U5_REJECTED;
        return true;
    }
    if (result.intent_emitted) {
        runtime->pending_u5_reply = runtime->completed_reply;
        runtime->completed_reply = (companion_s3_online_ai_runtime_reply_t){0};
        return true;
    }
    runtime->completed_reply.accepted = true;
    runtime->completed_reply.reason = COMPANION_S3_ONLINE_AI_RUNTIME_OK;
    return true;
}

bool companion_s3_online_ai_runtime_resolve_u5_decision(companion_s3_online_ai_runtime_t *runtime,
                                                        uint32_t request_id, bool accepted) {
    if (runtime == NULL || !runtime->initialized || request_id == 0U ||
        !runtime->pending_u5_reply.valid || runtime->pending_u5_reply.request_id != request_id ||
        runtime->completed_reply.valid) {
        return false;
    }
    runtime->completed_reply = runtime->pending_u5_reply;
    runtime->pending_u5_reply = (companion_s3_online_ai_runtime_reply_t){0};
    runtime->completed_reply.accepted = accepted;
    runtime->completed_reply.reason =
        accepted ? COMPANION_S3_ONLINE_AI_RUNTIME_OK : COMPANION_S3_ONLINE_AI_RUNTIME_U5_REJECTED;
    return true;
}

bool companion_s3_online_ai_runtime_take_reply(companion_s3_online_ai_runtime_t *runtime,
                                               uint32_t request_id,
                                               companion_s3_online_ai_runtime_reply_t *reply) {
    if (runtime == NULL || !runtime->initialized || reply == NULL || request_id == 0U ||
        !runtime->completed_reply.valid || runtime->completed_reply.request_id != request_id) {
        return false;
    }
    *reply = runtime->completed_reply;
    runtime->completed_reply = (companion_s3_online_ai_runtime_reply_t){0};
    return true;
}
