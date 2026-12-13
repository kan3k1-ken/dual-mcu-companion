#include "perception_tracker.h"

#include <stddef.h>

static companion_s3_tracker_result_t stopped(companion_s3_tracker_reason_t reason) {
    return (companion_s3_tracker_result_t){
        .accepted = false,
        .reason = reason,
        .intent = COMPANION_INTENT_STOP,
        .course = COMPANION_S3_TRACKER_COURSE_NONE,
    };
}

companion_s3_tracker_result_t
companion_s3_tracker_step(const companion_s3_tracker_observation_t *observation) {
    if (observation == NULL) {
        return stopped(COMPANION_S3_TRACKER_REASON_INVALID_INPUT);
    }
    if (!observation->target_present) {
        return stopped(COMPANION_S3_TRACKER_REASON_TARGET_LOST);
    }
    if (!observation->distance_valid) {
        return stopped(COMPANION_S3_TRACKER_REASON_SENSOR_INVALID);
    }
    if (observation->age_ms > COMPANION_S3_TRACKER_MAX_OBSERVATION_AGE_MS) {
        return stopped(COMPANION_S3_TRACKER_REASON_TARGET_STALE);
    }
    if (!observation->manual_motion_enabled) {
        return stopped(COMPANION_S3_TRACKER_REASON_MOBILITY_NOT_ENABLED);
    }
    if (observation->horizontal_offset_mm < -COMPANION_S3_TRACKER_LATERAL_DEADBAND_MM) {
        return (companion_s3_tracker_result_t){
            .accepted = true,
            .reason = COMPANION_S3_TRACKER_REASON_OK,
            .intent = COMPANION_INTENT_TURN,
            .course = COMPANION_S3_TRACKER_COURSE_LEFT,
        };
    }
    if (observation->horizontal_offset_mm > COMPANION_S3_TRACKER_LATERAL_DEADBAND_MM) {
        return (companion_s3_tracker_result_t){
            .accepted = true,
            .reason = COMPANION_S3_TRACKER_REASON_OK,
            .intent = COMPANION_INTENT_TURN,
            .course = COMPANION_S3_TRACKER_COURSE_RIGHT,
        };
    }
    if (observation->distance_mm >
        COMPANION_S3_TRACKER_DESIRED_DISTANCE_MM + COMPANION_S3_TRACKER_DISTANCE_TOLERANCE_MM) {
        return (companion_s3_tracker_result_t){
            .accepted = true,
            .reason = COMPANION_S3_TRACKER_REASON_OK,
            .intent = COMPANION_INTENT_MOVE_LINEAR,
            .course = COMPANION_S3_TRACKER_COURSE_FORWARD,
        };
    }
    return (companion_s3_tracker_result_t){
        .accepted = true,
        .reason = COMPANION_S3_TRACKER_REASON_OK,
        .intent = COMPANION_INTENT_LOOK_AT,
        .course = COMPANION_S3_TRACKER_COURSE_NONE,
    };
}
