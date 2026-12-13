#ifndef COMPANION_S3_ESPCLAW_OFFICIAL_CALL_QUEUE_H
#define COMPANION_S3_ESPCLAW_OFFICIAL_CALL_QUEUE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_S3_ESPCLAW_OFFICIAL_CALL_SESSION_MAX 96U
#define COMPANION_S3_ESPCLAW_OFFICIAL_CALL_TOOL_MAX 96U
#define COMPANION_S3_ESPCLAW_OFFICIAL_CALL_ARGUMENTS_MAX 1024U
#define COMPANION_S3_ESPCLAW_OFFICIAL_CALL_RESULT_MAX 1280U

typedef enum {
    COMPANION_S3_ESPCLAW_OFFICIAL_CALL_IDLE = 0,
    COMPANION_S3_ESPCLAW_OFFICIAL_CALL_QUEUED,
    COMPANION_S3_ESPCLAW_OFFICIAL_CALL_RUNNING,
    COMPANION_S3_ESPCLAW_OFFICIAL_CALL_COMPLETED
} companion_s3_espclaw_official_call_state_t;

typedef struct {
    char session_id[COMPANION_S3_ESPCLAW_OFFICIAL_CALL_SESSION_MAX + 1U];
    char tool_name[COMPANION_S3_ESPCLAW_OFFICIAL_CALL_TOOL_MAX + 1U];
    char arguments_json[COMPANION_S3_ESPCLAW_OFFICIAL_CALL_ARGUMENTS_MAX + 1U];
    uint32_t generation;
    uint32_t request_id;
    uint32_t submitted_at_ms;
} companion_s3_espclaw_official_call_t;

typedef struct {
    char bound_session_id[COMPANION_S3_ESPCLAW_OFFICIAL_CALL_SESSION_MAX + 1U];
    companion_s3_espclaw_official_call_t call;
    char result_json[COMPANION_S3_ESPCLAW_OFFICIAL_CALL_RESULT_MAX + 1U];
    uint32_t generation;
    companion_s3_espclaw_official_call_state_t state;
} companion_s3_espclaw_official_call_queue_t;

void companion_s3_espclaw_official_call_queue_init(
    companion_s3_espclaw_official_call_queue_t *queue);
bool companion_s3_espclaw_official_call_queue_bind_session(
    companion_s3_espclaw_official_call_queue_t *queue, const char *session_id);
bool companion_s3_espclaw_official_call_queue_clear_session(
    companion_s3_espclaw_official_call_queue_t *queue, const char *session_id);
bool companion_s3_espclaw_official_call_queue_submit(
    companion_s3_espclaw_official_call_queue_t *queue, const char *session_id,
    const char *tool_name, const char *arguments_json, uint32_t request_id, uint32_t now_ms);
bool companion_s3_espclaw_official_call_queue_take_call(
    companion_s3_espclaw_official_call_queue_t *queue, const char *session_id,
    companion_s3_espclaw_official_call_t *call);
bool companion_s3_espclaw_official_call_queue_cancel(
    companion_s3_espclaw_official_call_queue_t *queue, const char *session_id, uint32_t request_id);
bool companion_s3_espclaw_official_call_queue_complete(
    companion_s3_espclaw_official_call_queue_t *queue, uint32_t generation, const char *session_id,
    uint32_t request_id, const char *result_json);
bool companion_s3_espclaw_official_call_queue_take_result(
    companion_s3_espclaw_official_call_queue_t *queue, const char *session_id, uint32_t *request_id,
    char *output, size_t output_size);

#endif
