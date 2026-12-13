#include "resource_scheduler.h"

#include <stddef.h>

static bool valid_mode(companion_s3_mode_t mode) {
    return (mode >= COMPANION_S3_MODE_STANDBY) && (mode < COMPANION_S3_MODE_COUNT);
}

static bool valid_service(companion_s3_service_t service) {
    return (service >= COMPANION_S3_SERVICE_NONE) && (service < COMPANION_S3_SERVICE_COUNT);
}

static companion_s3_service_t expected_service(companion_s3_mode_t mode) {
    switch (mode) {
    case COMPANION_S3_MODE_STANDBY:
        return COMPANION_S3_SERVICE_NONE;
    case COMPANION_S3_MODE_CONVERSATION:
        return COMPANION_S3_SERVICE_VOICE_SESSION;
    case COMPANION_S3_MODE_VISION:
        return COMPANION_S3_SERVICE_VISION_INFERENCE;
    case COMPANION_S3_MODE_LOCAL_MODEL:
        return COMPANION_S3_SERVICE_LOCAL_MODEL_INFERENCE;
    case COMPANION_S3_MODE_REMOTE_OBSERVATION:
        return COMPANION_S3_SERVICE_IMAGE_CAPTURE_OR_UPLOAD;
    default:
        return COMPANION_S3_SERVICE_COUNT;
    }
}

static bool valid_state(const companion_s3_scheduler_state_t *state) {
    return (state != NULL) && valid_mode(state->mode) && valid_service(state->active_service) &&
           (state->active_service == expected_service(state->mode));
}

static companion_s3_scheduler_result_t rejected(companion_s3_scheduler_reason_t reason) {
    return (companion_s3_scheduler_result_t){.accepted = false, .reason = reason};
}

bool companion_s3_scheduler_init(companion_s3_scheduler_state_t *state) {
    if (state == NULL) {
        return false;
    }
    state->mode = COMPANION_S3_MODE_STANDBY;
    state->active_service = COMPANION_S3_SERVICE_NONE;
    return true;
}

companion_s3_scheduler_result_t companion_s3_scheduler_select(companion_s3_scheduler_state_t *state,
                                                              companion_s3_mode_t mode,
                                                              companion_s3_service_t service) {
    companion_s3_service_t expected;

    if (!valid_state(state) || !valid_mode(mode) || !valid_service(service)) {
        return rejected(COMPANION_S3_SCHEDULER_INVALID_INPUT);
    }

    expected = expected_service(mode);
    if (service != expected) {
        return rejected(COMPANION_S3_SCHEDULER_MODE_SERVICE_MISMATCH);
    }

    if (mode == COMPANION_S3_MODE_STANDBY) {
        if (state->active_service != COMPANION_S3_SERVICE_NONE) {
            return rejected(COMPANION_S3_SCHEDULER_HIGH_LOAD_BUSY);
        }
        state->mode = mode;
        state->active_service = service;
        return (companion_s3_scheduler_result_t){.accepted = true,
                                                 .reason = COMPANION_S3_SCHEDULER_OK};
    }

    if (state->active_service != COMPANION_S3_SERVICE_NONE) {
        return rejected(COMPANION_S3_SCHEDULER_HIGH_LOAD_BUSY);
    }

    state->mode = mode;
    state->active_service = service;
    return (companion_s3_scheduler_result_t){.accepted = true, .reason = COMPANION_S3_SCHEDULER_OK};
}

bool companion_s3_scheduler_release(companion_s3_scheduler_state_t *state) {
    if (!valid_state(state)) {
        return false;
    }
    state->mode = COMPANION_S3_MODE_STANDBY;
    state->active_service = COMPANION_S3_SERVICE_NONE;
    return true;
}
