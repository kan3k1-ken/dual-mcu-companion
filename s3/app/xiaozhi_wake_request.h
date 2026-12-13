#ifndef COMPANION_S3_XIAOZHI_WAKE_REQUEST_H
#define COMPANION_S3_XIAOZHI_WAKE_REQUEST_H

#include <stdbool.h>
#include <stdint.h>

#define COMPANION_S3_XIAOZHI_WAKE_REQUEST_TTL_MS (15000U)

typedef struct {
    bool pending;
    uint32_t raised_at_ms;
} companion_s3_xiaozhi_wake_request_t;

bool companion_s3_xiaozhi_wake_request_raise(companion_s3_xiaozhi_wake_request_t *request,
                                             uint32_t now_ms);
bool companion_s3_xiaozhi_wake_request_pending(const companion_s3_xiaozhi_wake_request_t *request);
bool companion_s3_xiaozhi_wake_request_expire(companion_s3_xiaozhi_wake_request_t *request,
                                              uint32_t now_ms);
bool companion_s3_xiaozhi_wake_request_consume(companion_s3_xiaozhi_wake_request_t *request,
                                               bool session_ready);
bool companion_s3_xiaozhi_wake_request_cancel(companion_s3_xiaozhi_wake_request_t *request);

#endif
