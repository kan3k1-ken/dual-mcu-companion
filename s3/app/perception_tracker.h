#ifndef COMPANION_S3_PERCEPTION_TRACKER_H
#define COMPANION_S3_PERCEPTION_TRACKER_H

#include <stdbool.h>
#include <stdint.h>

#include "companion_contracts.h"

#define COMPANION_S3_TRACKER_MAX_OBSERVATION_AGE_MS (1000U)
#define COMPANION_S3_TRACKER_DESIRED_DISTANCE_MM (600U)
#define COMPANION_S3_TRACKER_DISTANCE_TOLERANCE_MM (100U)
#define COMPANION_S3_TRACKER_LATERAL_DEADBAND_MM (100)

typedef enum {
    COMPANION_S3_TRACKER_COURSE_NONE = 0,
    COMPANION_S3_TRACKER_COURSE_FORWARD,
    COMPANION_S3_TRACKER_COURSE_LEFT,
    COMPANION_S3_TRACKER_COURSE_RIGHT,
    COMPANION_S3_TRACKER_COURSE_COUNT
} companion_s3_tracker_course_t;

typedef enum {
    COMPANION_S3_TRACKER_REASON_OK = 0,
    COMPANION_S3_TRACKER_REASON_INVALID_INPUT,
    COMPANION_S3_TRACKER_REASON_TARGET_LOST,
    COMPANION_S3_TRACKER_REASON_SENSOR_INVALID,
    COMPANION_S3_TRACKER_REASON_TARGET_STALE,
    COMPANION_S3_TRACKER_REASON_MOBILITY_NOT_ENABLED
} companion_s3_tracker_reason_t;

typedef struct {
    bool target_present;
    bool distance_valid;
    uint32_t distance_mm;
    int32_t horizontal_offset_mm;
    uint32_t age_ms;
    bool manual_motion_enabled;
} companion_s3_tracker_observation_t;

typedef struct {
    bool accepted;
    companion_s3_tracker_reason_t reason;
    companion_intent_t intent;
    companion_s3_tracker_course_t course;
} companion_s3_tracker_result_t;

/**
 * Owner: S3 perception/intent task. Converts a bounded observation into a
 * high-level intent only. It never emits actuator values and never claims that
 * a physical chassis moved. Manual-motion permission is an explicit test/HIL
 * gate and must be false by default.
 */
companion_s3_tracker_result_t
companion_s3_tracker_step(const companion_s3_tracker_observation_t *observation);

#endif
