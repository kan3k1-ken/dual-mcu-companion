#include "xiaozhi_wake_request.h"

#include <stddef.h>

bool companion_s3_xiaozhi_wake_request_raise(companion_s3_xiaozhi_wake_request_t *request,
                                             uint32_t now_ms) {
    if (request == NULL || request->pending) {
        return false;
    }
    request->pending = true;
    request->raised_at_ms = now_ms;
    return true;
}

bool companion_s3_xiaozhi_wake_request_pending(const companion_s3_xiaozhi_wake_request_t *request) {
    return request != NULL && request->pending;
}

bool companion_s3_xiaozhi_wake_request_expire(companion_s3_xiaozhi_wake_request_t *request,
                                              uint32_t now_ms) {
    if (request == NULL || !request->pending ||
        (uint32_t)(now_ms - request->raised_at_ms) < COMPANION_S3_XIAOZHI_WAKE_REQUEST_TTL_MS) {
        return false;
    }
    request->pending = false;
    request->raised_at_ms = 0U;
    return true;
}

bool companion_s3_xiaozhi_wake_request_consume(companion_s3_xiaozhi_wake_request_t *request,
                                               bool session_ready) {
    if (request == NULL || !request->pending || !session_ready) {
        return false;
    }
    request->pending = false;
    request->raised_at_ms = 0U;
    return true;
}

bool companion_s3_xiaozhi_wake_request_cancel(companion_s3_xiaozhi_wake_request_t *request) {
    if (request == NULL || !request->pending) {
        return false;
    }
    request->pending = false;
    request->raised_at_ms = 0U;
    return true;
}
