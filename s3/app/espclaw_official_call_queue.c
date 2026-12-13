#include "espclaw_official_call_queue.h"

#include <string.h>

static bool bounded_length(const char *value, size_t maximum, size_t *length) {
    size_t index;

    if (value == NULL || length == NULL || value[0] == '\0') {
        return false;
    }
    for (index = 0U; index <= maximum; ++index) {
        if (value[index] == '\0') {
            *length = index;
            return true;
        }
    }
    return false;
}

static uint32_t next_generation(uint32_t generation) {
    ++generation;
    return generation == 0U ? 1U : generation;
}

static void clear_call(companion_s3_espclaw_official_call_queue_t *queue) {
    queue->call = (companion_s3_espclaw_official_call_t){0};
    queue->result_json[0] = '\0';
    queue->state = COMPANION_S3_ESPCLAW_OFFICIAL_CALL_IDLE;
}

static bool session_matches(const companion_s3_espclaw_official_call_queue_t *queue,
                            const char *session_id) {
    return queue != NULL && session_id != NULL && session_id[0] != '\0' &&
           queue->bound_session_id[0] != '\0' && strcmp(queue->bound_session_id, session_id) == 0;
}

void companion_s3_espclaw_official_call_queue_init(
    companion_s3_espclaw_official_call_queue_t *queue) {
    if (queue != NULL) {
        *queue = (companion_s3_espclaw_official_call_queue_t){0};
    }
}

bool companion_s3_espclaw_official_call_queue_bind_session(
    companion_s3_espclaw_official_call_queue_t *queue, const char *session_id) {
    size_t session_bytes;

    if (queue == NULL || !bounded_length(session_id, COMPANION_S3_ESPCLAW_OFFICIAL_CALL_SESSION_MAX,
                                         &session_bytes)) {
        return false;
    }
    if (session_matches(queue, session_id)) {
        return true;
    }
    queue->generation = next_generation(queue->generation);
    clear_call(queue);
    (void)memcpy(queue->bound_session_id, session_id, session_bytes + 1U);
    return true;
}

bool companion_s3_espclaw_official_call_queue_clear_session(
    companion_s3_espclaw_official_call_queue_t *queue, const char *session_id) {
    if (!session_matches(queue, session_id)) {
        return false;
    }
    queue->generation = next_generation(queue->generation);
    queue->bound_session_id[0] = '\0';
    clear_call(queue);
    return true;
}

bool companion_s3_espclaw_official_call_queue_submit(
    companion_s3_espclaw_official_call_queue_t *queue, const char *session_id,
    const char *tool_name, const char *arguments_json, uint32_t request_id, uint32_t now_ms) {
    size_t session_bytes;
    size_t tool_bytes;
    size_t arguments_bytes;

    if (!session_matches(queue, session_id) ||
        queue->state != COMPANION_S3_ESPCLAW_OFFICIAL_CALL_IDLE || request_id == 0U ||
        now_ms == 0U ||
        !bounded_length(session_id, COMPANION_S3_ESPCLAW_OFFICIAL_CALL_SESSION_MAX,
                        &session_bytes) ||
        !bounded_length(tool_name, COMPANION_S3_ESPCLAW_OFFICIAL_CALL_TOOL_MAX, &tool_bytes) ||
        !bounded_length(arguments_json, COMPANION_S3_ESPCLAW_OFFICIAL_CALL_ARGUMENTS_MAX,
                        &arguments_bytes)) {
        return false;
    }
    (void)memcpy(queue->call.session_id, session_id, session_bytes + 1U);
    (void)memcpy(queue->call.tool_name, tool_name, tool_bytes + 1U);
    (void)memcpy(queue->call.arguments_json, arguments_json, arguments_bytes + 1U);
    queue->call.generation = queue->generation;
    queue->call.request_id = request_id;
    queue->call.submitted_at_ms = now_ms;
    queue->state = COMPANION_S3_ESPCLAW_OFFICIAL_CALL_QUEUED;
    return true;
}

bool companion_s3_espclaw_official_call_queue_take_call(
    companion_s3_espclaw_official_call_queue_t *queue, const char *session_id,
    companion_s3_espclaw_official_call_t *call) {
    if (!session_matches(queue, session_id) || call == NULL ||
        queue->state != COMPANION_S3_ESPCLAW_OFFICIAL_CALL_QUEUED) {
        return false;
    }
    *call = queue->call;
    queue->state = COMPANION_S3_ESPCLAW_OFFICIAL_CALL_RUNNING;
    return true;
}

bool companion_s3_espclaw_official_call_queue_cancel(
    companion_s3_espclaw_official_call_queue_t *queue, const char *session_id,
    uint32_t request_id) {
    if (!session_matches(queue, session_id) || request_id == 0U ||
        queue->state == COMPANION_S3_ESPCLAW_OFFICIAL_CALL_IDLE ||
        queue->call.request_id != request_id) {
        return false;
    }
    queue->generation = next_generation(queue->generation);
    clear_call(queue);
    return true;
}

bool companion_s3_espclaw_official_call_queue_complete(
    companion_s3_espclaw_official_call_queue_t *queue, uint32_t generation, const char *session_id,
    uint32_t request_id, const char *result_json) {
    size_t result_bytes;

    if (!session_matches(queue, session_id) || generation == 0U || request_id == 0U ||
        queue->state != COMPANION_S3_ESPCLAW_OFFICIAL_CALL_RUNNING ||
        generation != queue->generation || generation != queue->call.generation ||
        request_id != queue->call.request_id || strcmp(session_id, queue->call.session_id) != 0 ||
        !bounded_length(result_json, COMPANION_S3_ESPCLAW_OFFICIAL_CALL_RESULT_MAX,
                        &result_bytes)) {
        return false;
    }
    (void)memcpy(queue->result_json, result_json, result_bytes + 1U);
    queue->state = COMPANION_S3_ESPCLAW_OFFICIAL_CALL_COMPLETED;
    return true;
}

bool companion_s3_espclaw_official_call_queue_take_result(
    companion_s3_espclaw_official_call_queue_t *queue, const char *session_id, uint32_t *request_id,
    char *output, size_t output_size) {
    size_t result_bytes;

    if (!session_matches(queue, session_id) || request_id == NULL || output == NULL ||
        queue->state != COMPANION_S3_ESPCLAW_OFFICIAL_CALL_COMPLETED) {
        return false;
    }
    result_bytes = strlen(queue->result_json);
    if (result_bytes == 0U || result_bytes + 1U > output_size) {
        return false;
    }
    *request_id = queue->call.request_id;
    (void)memcpy(output, queue->result_json, result_bytes + 1U);
    clear_call(queue);
    return true;
}
