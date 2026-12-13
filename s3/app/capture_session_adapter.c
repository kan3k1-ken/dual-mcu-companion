#include "capture_session_adapter.h"

#include <stddef.h>

static companion_s3_capture_session_result_t
rejected(companion_s3_capture_session_reason_t reason) {
    return (companion_s3_capture_session_result_t){.accepted = false, .reason = reason};
}

static bool valid_kind(companion_s3_capture_session_kind_t kind) {
    return kind >= COMPANION_S3_CAPTURE_SESSION_CAMERA && kind < COMPANION_S3_CAPTURE_SESSION_COUNT;
}

static companion_s3_capture_t capture_for(companion_s3_capture_session_kind_t kind) {
    return kind == COMPANION_S3_CAPTURE_SESSION_CAMERA ? COMPANION_S3_CAPTURE_CAMERA
                                                       : COMPANION_S3_CAPTURE_MICROPHONE;
}

static companion_s3_mode_t mode_for(companion_s3_capture_session_kind_t kind) {
    return kind == COMPANION_S3_CAPTURE_SESSION_CAMERA ? COMPANION_S3_MODE_REMOTE_OBSERVATION
                                                       : COMPANION_S3_MODE_CONVERSATION;
}

static companion_s3_service_t service_for(companion_s3_capture_session_kind_t kind) {
    return kind == COMPANION_S3_CAPTURE_SESSION_CAMERA
               ? COMPANION_S3_SERVICE_IMAGE_CAPTURE_OR_UPLOAD
               : COMPANION_S3_SERVICE_VOICE_SESSION;
}

static bool owns_scheduler_reservation(const companion_s3_capture_session_adapter_t *adapter,
                                       const companion_s3_scheduler_state_t *scheduler) {
    return scheduler->mode == mode_for(adapter->kind) &&
           scheduler->active_service == service_for(adapter->kind);
}

bool companion_s3_capture_session_adapter_init(companion_s3_capture_session_adapter_t *adapter,
                                               companion_s3_capture_session_kind_t kind) {
    if (adapter == NULL || !valid_kind(kind)) {
        return false;
    }
    adapter->state = COMPANION_S3_CAPTURE_SESSION_IDLE;
    adapter->kind = kind;
    return true;
}

companion_s3_capture_session_result_t
companion_s3_capture_session_start(companion_s3_capture_session_adapter_t *adapter,
                                   companion_s3_scheduler_state_t *scheduler,
                                   const companion_s3_privacy_context_t *privacy,
                                   const companion_s3_capture_session_backend_t *backend) {
    companion_s3_scheduler_result_t reservation;

    if (adapter == NULL || scheduler == NULL || !valid_kind(adapter->kind) || privacy == NULL ||
        backend == NULL || backend->start == NULL) {
        return rejected(COMPANION_S3_CAPTURE_SESSION_INVALID_INPUT);
    }
    if (adapter->state != COMPANION_S3_CAPTURE_SESSION_IDLE) {
        return rejected(COMPANION_S3_CAPTURE_SESSION_INVALID_STATE);
    }
    if (companion_s3_capture_allowed(privacy, capture_for(adapter->kind)) !=
        COMPANION_S3_CAPTURE_ALLOWED) {
        return rejected(COMPANION_S3_CAPTURE_SESSION_PRIVACY_REJECTED);
    }
    reservation = companion_s3_scheduler_select(scheduler, mode_for(adapter->kind),
                                                service_for(adapter->kind));
    if (!reservation.accepted) {
        return rejected(COMPANION_S3_CAPTURE_SESSION_RESOURCE_BUSY);
    }
    if (!backend->start(backend->context, capture_for(adapter->kind))) {
        (void)companion_s3_scheduler_release(scheduler);
        adapter->state = COMPANION_S3_CAPTURE_SESSION_FAULT;
        return rejected(COMPANION_S3_CAPTURE_SESSION_BACKEND_START_FAILED);
    }
    adapter->state = COMPANION_S3_CAPTURE_SESSION_ACTIVE;
    return (companion_s3_capture_session_result_t){.accepted = true,
                                                   .reason = COMPANION_S3_CAPTURE_SESSION_OK};
}

companion_s3_capture_session_result_t
companion_s3_capture_session_stop(companion_s3_capture_session_adapter_t *adapter,
                                  companion_s3_scheduler_state_t *scheduler,
                                  const companion_s3_capture_session_backend_t *backend) {
    bool stopped;

    if (adapter == NULL || scheduler == NULL || !valid_kind(adapter->kind) || backend == NULL ||
        backend->stop == NULL) {
        return rejected(COMPANION_S3_CAPTURE_SESSION_INVALID_INPUT);
    }
    if (adapter->state != COMPANION_S3_CAPTURE_SESSION_ACTIVE) {
        return rejected(COMPANION_S3_CAPTURE_SESSION_INVALID_STATE);
    }
    if (!owns_scheduler_reservation(adapter, scheduler)) {
        adapter->state = COMPANION_S3_CAPTURE_SESSION_FAULT;
        return rejected(COMPANION_S3_CAPTURE_SESSION_INVALID_STATE);
    }
    stopped = backend->stop(backend->context, capture_for(adapter->kind));
    (void)companion_s3_scheduler_release(scheduler);
    if (!stopped) {
        adapter->state = COMPANION_S3_CAPTURE_SESSION_FAULT;
        return rejected(COMPANION_S3_CAPTURE_SESSION_BACKEND_STOP_FAILED);
    }
    adapter->state = COMPANION_S3_CAPTURE_SESSION_IDLE;
    return (companion_s3_capture_session_result_t){.accepted = true,
                                                   .reason = COMPANION_S3_CAPTURE_SESSION_OK};
}
