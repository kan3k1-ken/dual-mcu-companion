#ifndef COMPANION_S3_CAMERA_PERCEPTION_TARGET_COMPOSITION_H
#define COMPANION_S3_CAMERA_PERCEPTION_TARGET_COMPOSITION_H

#include "camera_target_backend.h"
#include "capture_session_adapter.h"

#include <stdbool.h>
#include <stddef.h>

typedef enum {
    COMPANION_S3_CAMERA_PERCEPTION_UNAVAILABLE = 0,
    COMPANION_S3_CAMERA_PERCEPTION_READY,
    COMPANION_S3_CAMERA_PERCEPTION_ACTIVE,
    COMPANION_S3_CAMERA_PERCEPTION_FAULT
} companion_s3_camera_perception_target_state_t;

typedef struct {
    companion_s3_camera_target_backend_t camera;
    companion_s3_capture_session_adapter_t session;
    companion_s3_capture_session_backend_t session_backend;
    bool initialized;
    bool physical_binding_released;
} companion_s3_camera_perception_target_composition_t;

/**
 * Binds one camera backend to the S3 camera privacy/session boundary.
 *
 * When physical_binding_released is false, the composition is initialized as
 * UNAVAILABLE and retains no usable camera backend. This is the default board
 * profile until named physical evidence is approved. The function performs no
 * camera I/O itself.
 */
bool companion_s3_camera_perception_target_composition_init(
    companion_s3_camera_perception_target_composition_t *composition,
    const companion_s3_camera_target_ops_t *camera_ops, void *camera_context, size_t frame_capacity,
    bool physical_binding_released);

companion_s3_camera_perception_target_state_t
companion_s3_camera_perception_target_composition_state(
    const companion_s3_camera_perception_target_composition_t *composition);

companion_s3_capture_session_result_t companion_s3_camera_perception_target_composition_start(
    companion_s3_camera_perception_target_composition_t *composition,
    companion_s3_scheduler_state_t *scheduler, const companion_s3_privacy_context_t *privacy);

/** Captures one bounded JPEG only while an admitted camera session is active. */
bool companion_s3_camera_perception_target_composition_capture(
    companion_s3_camera_perception_target_composition_t *composition, void *buffer, size_t capacity,
    size_t *length);

companion_s3_capture_session_result_t companion_s3_camera_perception_target_composition_stop(
    companion_s3_camera_perception_target_composition_t *composition,
    companion_s3_scheduler_state_t *scheduler);

/** Deinitializes a non-active composition and clears all backend references. */
companion_s3_capture_session_result_t companion_s3_camera_perception_target_composition_deinit(
    companion_s3_camera_perception_target_composition_t *composition,
    companion_s3_scheduler_state_t *scheduler);

#endif
