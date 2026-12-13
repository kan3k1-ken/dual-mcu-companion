#include "s3_link_supervisor.h"

#include <stddef.h>

static companion_u5_s3_link_result_t unavailable_result(companion_u5_s3_link_supervisor_t *state) {
    state->recovery_required = true;
    state->state = COMPANION_U5_S3_LINK_UNAVAILABLE;
    return (companion_u5_s3_link_result_t){
        .valid = true,
        .healthy = false,
        .state = COMPANION_U5_S3_LINK_UNAVAILABLE,
    };
}

static bool fresh_at(uint32_t now_ms, uint32_t timestamp_ms) {
    uint32_t age_ms = now_ms - timestamp_ms;

    return (age_ms < COMPANION_MAX_MONOTONIC_INTERVAL_MS) &&
           (age_ms <= COMPANION_U5_S3_LINK_HEARTBEAT_TIMEOUT_MS);
}

static bool strictly_newer(uint32_t candidate, uint32_t previous) {
    uint32_t distance = candidate - previous;

    return (distance != 0U) && (distance < COMPANION_MAX_MONOTONIC_INTERVAL_MS);
}

companion_u5_s3_link_result_t
companion_u5_s3_link_supervise(companion_u5_s3_link_supervisor_t *state,
                               const companion_u5_s3_link_heartbeat_t *heartbeat, uint32_t now_ms) {
    if (state == NULL) {
        return (companion_u5_s3_link_result_t){0};
    }

    if ((heartbeat != NULL) && heartbeat->present) {
        if (!heartbeat->verified || !fresh_at(now_ms, heartbeat->received_at_ms) ||
            (state->has_heartbeat && !strictly_newer(heartbeat->sequence, state->last_sequence))) {
            return unavailable_result(state);
        }

        state->has_heartbeat = true;
        state->recovery_required = false;
        state->last_sequence = heartbeat->sequence;
        state->last_seen_ms = heartbeat->received_at_ms;
        state->state = COMPANION_U5_S3_LINK_HEALTHY;
        return (companion_u5_s3_link_result_t){
            .valid = true,
            .healthy = true,
            .state = COMPANION_U5_S3_LINK_HEALTHY,
        };
    }

    if (!state->has_heartbeat || state->recovery_required ||
        !fresh_at(now_ms, state->last_seen_ms)) {
        return unavailable_result(state);
    }

    state->state = COMPANION_U5_S3_LINK_HEALTHY;
    return (companion_u5_s3_link_result_t){
        .valid = true,
        .healthy = true,
        .state = COMPANION_U5_S3_LINK_HEALTHY,
    };
}
