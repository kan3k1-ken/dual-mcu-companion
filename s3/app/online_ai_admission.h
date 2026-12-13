#ifndef COMPANION_S3_ONLINE_AI_ADMISSION_H
#define COMPANION_S3_ONLINE_AI_ADMISSION_H

#include "lan_http_runtime.h"
#include "online_ai_runtime.h"

typedef enum {
    COMPANION_S3_ONLINE_AI_ADMISSION_OK = 0,
    COMPANION_S3_ONLINE_AI_ADMISSION_INVALID_REQUEST,
    COMPANION_S3_ONLINE_AI_ADMISSION_AUTH_REQUIRED,
    COMPANION_S3_ONLINE_AI_ADMISSION_OFFLINE,
    COMPANION_S3_ONLINE_AI_ADMISSION_COUNT
} companion_s3_online_ai_admission_reason_t;

/* Converts an already parsed LAN text_request into a bounded online-AI turn.
 * The caller owns serialization of the LAN runtime and online FIFO. This
 * function has no I/O, allocation, provider access, or U5 side effect. */
companion_s3_online_ai_admission_reason_t companion_s3_online_ai_admit_lan_text(
    const companion_s3_lan_http_runtime_t *lan, const companion_s3_lan_http_request_t *request,
    uint32_t now_ms, companion_s3_online_ai_runtime_request_t *turn);

#endif
