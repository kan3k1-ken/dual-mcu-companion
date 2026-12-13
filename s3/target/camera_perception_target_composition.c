#include "camera_perception_target_composition.h"

#include <stddef.h>
#include <string.h>

static companion_s3_capture_session_result_t
rejected(companion_s3_capture_session_reason_t reason) {
    return (companion_s3_capture_session_result_t){.accepted = false, .reason = reason};
}

static bool valid_camera_ops(const companion_s3_camera_target_ops_t *ops) {
    return ops != NULL && ops->init != NULL && ops->capture != NULL && ops->stop != NULL &&
           ops->deinit != NULL;
}

static bool session_start(void *context, companion_s3_capture_t capture) {
    companion_s3_camera_perception_target_composition_t *composition = context;

    return composition != NULL && capture == COMPANION_S3_CAPTURE_CAMERA &&
           companion_s3_camera_target_start(&composition->camera);
}

static bool session_stop(void *context, companion_s3_capture_t capture) {
    companion_s3_camera_perception_target_composition_t *composition = context;

    return composition != NULL && capture == COMPANION_S3_CAPTURE_CAMERA &&
           companion_s3_camera_target_stop(&composition->camera);
}

static companion_s3_camera_perception_target_state_t
state_from_members(const companion_s3_camera_perception_target_composition_t *composition) {
    if (composition == NULL || !composition->initialized ||
        !composition->physical_binding_released) {
        return COMPANION_S3_CAMERA_PERCEPTION_UNAVAILABLE;
    }
    if (composition->camera.state == COMPANION_S3_CAMERA_TARGET_FAULT ||
        composition->session.state == COMPANION_S3_CAPTURE_SESSION_FAULT) {
        return COMPANION_S3_CAMERA_PERCEPTION_FAULT;
    }
    if (composition->session.state == COMPANION_S3_CAPTURE_SESSION_ACTIVE) {
        return COMPANION_S3_CAMERA_PERCEPTION_ACTIVE;
    }
    if (composition->camera.state == COMPANION_S3_CAMERA_TARGET_READY &&
        composition->session.state == COMPANION_S3_CAPTURE_SESSION_IDLE) {
        return COMPANION_S3_CAMERA_PERCEPTION_READY;
    }
    return COMPANION_S3_CAMERA_PERCEPTION_UNAVAILABLE;
}

bool companion_s3_camera_perception_target_composition_init(
    companion_s3_camera_perception_target_composition_t *composition,
    const companion_s3_camera_target_ops_t *camera_ops, void *camera_context, size_t frame_capacity,
    bool physical_binding_released) {
    if (composition == NULL || !valid_camera_ops(camera_ops) || camera_context == NULL ||
        frame_capacity == 0U) {
        return false;
    }
    (void)memset(composition, 0, sizeof(*composition));
    if (!companion_s3_capture_session_adapter_init(&composition->session,
                                                   COMPANION_S3_CAPTURE_SESSION_CAMERA)) {
        return false;
    }
    composition->session_backend = (companion_s3_capture_session_backend_t){
        .context = composition,
        .start = session_start,
        .stop = session_stop,
    };
    composition->physical_binding_released = physical_binding_released;
    composition->initialized = true;

    if (!physical_binding_released) {
        return true;
    }
    if (!companion_s3_camera_target_bind(&composition->camera, camera_ops, camera_context,
                                         frame_capacity, true)) {
        (void)memset(composition, 0, sizeof(*composition));
        return false;
    }
    return true;
}

companion_s3_camera_perception_target_state_t
companion_s3_camera_perception_target_composition_state(
    const companion_s3_camera_perception_target_composition_t *composition) {
    return state_from_members(composition);
}

companion_s3_capture_session_result_t companion_s3_camera_perception_target_composition_start(
    companion_s3_camera_perception_target_composition_t *composition,
    companion_s3_scheduler_state_t *scheduler, const companion_s3_privacy_context_t *privacy) {
    if (composition == NULL || !composition->initialized ||
        !composition->physical_binding_released ||
        composition->camera.state != COMPANION_S3_CAMERA_TARGET_READY) {
        return rejected(COMPANION_S3_CAPTURE_SESSION_INVALID_STATE);
    }
    return companion_s3_capture_session_start(&composition->session, scheduler, privacy,
                                              &composition->session_backend);
}

bool companion_s3_camera_perception_target_composition_capture(
    companion_s3_camera_perception_target_composition_t *composition, void *buffer, size_t capacity,
    size_t *length) {
    if (composition == NULL || !composition->initialized ||
        !composition->physical_binding_released) {
        if (length != NULL) {
            *length = 0U;
        }
        return false;
    }
    return companion_s3_camera_target_capture(&composition->camera, buffer, capacity, length);
}

companion_s3_capture_session_result_t companion_s3_camera_perception_target_composition_stop(
    companion_s3_camera_perception_target_composition_t *composition,
    companion_s3_scheduler_state_t *scheduler) {
    if (composition == NULL || !composition->initialized ||
        !composition->physical_binding_released) {
        return rejected(COMPANION_S3_CAPTURE_SESSION_INVALID_STATE);
    }
    return companion_s3_capture_session_stop(&composition->session, scheduler,
                                             &composition->session_backend);
}

companion_s3_capture_session_result_t companion_s3_camera_perception_target_composition_deinit(
    companion_s3_camera_perception_target_composition_t *composition,
    companion_s3_scheduler_state_t *scheduler) {
    if (composition == NULL || scheduler == NULL || !composition->initialized) {
        return rejected(COMPANION_S3_CAPTURE_SESSION_INVALID_INPUT);
    }
    if (composition->session.state == COMPANION_S3_CAPTURE_SESSION_ACTIVE) {
        return rejected(COMPANION_S3_CAPTURE_SESSION_INVALID_STATE);
    }
    if (composition->physical_binding_released &&
        composition->camera.state != COMPANION_S3_CAMERA_TARGET_UNBOUND &&
        !companion_s3_camera_target_deinit(&composition->camera)) {
        return rejected(COMPANION_S3_CAPTURE_SESSION_BACKEND_STOP_FAILED);
    }
    (void)memset(composition, 0, sizeof(*composition));
    return (companion_s3_capture_session_result_t){
        .accepted = true,
        .reason = COMPANION_S3_CAPTURE_SESSION_OK,
    };
}
