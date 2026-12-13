#include "camera_target_backend.h"

#include <stddef.h>

static bool valid_ops(const companion_s3_camera_target_ops_t *ops) {
    return ops != NULL && ops->init != NULL && ops->capture != NULL && ops->stop != NULL &&
           ops->deinit != NULL;
}

static void record_health(companion_s3_camera_target_backend_t *backend, bool success) {
    if (backend->read_health_time != NULL) {
        const uint32_t now_ms = backend->read_health_time();
        atomic_store_explicit(&backend->capture_health_event,
                              (now_ms & ~(uint32_t)1U) | (success ? 1U : 0U), memory_order_release);
    }
}

bool companion_s3_camera_target_bind(companion_s3_camera_target_backend_t *backend,
                                     const companion_s3_camera_target_ops_t *ops, void *context,
                                     size_t frame_capacity, bool physical_binding_released) {
    if (backend == NULL || !valid_ops(ops) || frame_capacity == 0U || !physical_binding_released) {
        return false;
    }
    *backend = (companion_s3_camera_target_backend_t){
        .state = COMPANION_S3_CAMERA_TARGET_READY,
        .ops = ops,
        .context = context,
        .frame_capacity = frame_capacity,
    };
    atomic_init(&backend->capture_health_event, 0U);
    return true;
}

bool companion_s3_camera_target_start(companion_s3_camera_target_backend_t *backend) {
    if (backend == NULL || backend->state != COMPANION_S3_CAMERA_TARGET_READY ||
        !backend->ops->init(backend->context)) {
        if (backend != NULL && backend->state == COMPANION_S3_CAMERA_TARGET_READY) {
            backend->state = COMPANION_S3_CAMERA_TARGET_FAULT;
            record_health(backend, false);
        }
        return false;
    }
    backend->state = COMPANION_S3_CAMERA_TARGET_ACTIVE;
    return true;
}

bool companion_s3_camera_target_capture(companion_s3_camera_target_backend_t *backend, void *buffer,
                                        size_t capacity, size_t *length) {
    if (length != NULL) {
        *length = 0U;
    }
    if (backend == NULL || backend->state != COMPANION_S3_CAMERA_TARGET_ACTIVE || buffer == NULL ||
        length == NULL || capacity < backend->frame_capacity) {
        return false;
    }
    if (!backend->ops->capture(backend->context, buffer, backend->frame_capacity, length) ||
        *length == 0U || *length > backend->frame_capacity) {
        *length = 0U;
        backend->state = COMPANION_S3_CAMERA_TARGET_FAULT;
        record_health(backend, false);
        return false;
    }
    record_health(backend, true);
    return true;
}

bool companion_s3_camera_target_stop(companion_s3_camera_target_backend_t *backend) {
    if (backend == NULL || backend->ops == NULL) {
        return false;
    }
    if (backend->state == COMPANION_S3_CAMERA_TARGET_FAULT) {
        return companion_s3_camera_target_deinit(backend);
    }
    if (backend->state != COMPANION_S3_CAMERA_TARGET_ACTIVE ||
        !backend->ops->stop(backend->context)) {
        if (backend->state == COMPANION_S3_CAMERA_TARGET_ACTIVE) {
            backend->state = COMPANION_S3_CAMERA_TARGET_FAULT;
            record_health(backend, false);
        }
        return false;
    }
    backend->state = COMPANION_S3_CAMERA_TARGET_READY;
    return true;
}

bool companion_s3_camera_target_deinit(companion_s3_camera_target_backend_t *backend) {
    if (backend == NULL || backend->state == COMPANION_S3_CAMERA_TARGET_UNBOUND ||
        backend->state == COMPANION_S3_CAMERA_TARGET_ACTIVE) {
        return false;
    }
    if (!backend->ops->deinit(backend->context)) {
        record_health(backend, false);
        return false;
    }
    backend->state = COMPANION_S3_CAMERA_TARGET_UNBOUND;
    backend->ops = NULL;
    backend->context = NULL;
    backend->frame_capacity = 0U;
    atomic_store_explicit(&backend->capture_health_event, 0U, memory_order_release);
    backend->read_health_time = NULL;
    return true;
}
