#include "safety_authority.h"

#include <stddef.h>

static bool companion_is_motion_intent(companion_intent_t intent) {
    return (intent == COMPANION_INTENT_DANCE) || (intent == COMPANION_INTENT_LOOK_AT) ||
           (intent == COMPANION_INTENT_MOVE_LINEAR) || (intent == COMPANION_INTENT_TURN) ||
           (intent == COMPANION_INTENT_POSE);
}

static companion_safety_result_t
companion_safety_result(bool accepted, bool side_effect_allowed, bool non_stop_action_permitted,
                        companion_safety_state_t state, companion_reason_t reason,
                        const companion_decision_context_t *decision) {
    companion_safety_result_t result = {
        .accepted = accepted,
        .side_effect_allowed = side_effect_allowed,
        .non_stop_action_permitted = non_stop_action_permitted,
        .state = state,
        .reason = reason,
        .audit =
            {
                .request_id = decision != NULL ? decision->request_id : 0U,
                .actor_role = decision != NULL ? decision->actor_role : COMPANION_ROLE_UNKNOWN,
                .decision = accepted ? COMPANION_DECISION_ACCEPTED : COMPANION_DECISION_REJECTED,
                .event_timestamp_ms = decision != NULL ? decision->evaluated_at_ms : 0U,
            },
    };
    return result;
}

static companion_safety_state_t
companion_safety_current_state(const companion_safety_inputs_t *inputs) {
    if (inputs->stop_requested || !inputs->power_ok) {
        return COMPANION_SAFETY_EMERGENCY_STOP;
    }
    if (!inputs->heartbeat_present) {
        return COMPANION_SAFETY_SAFE_IDLE;
    }
    if (!inputs->tof_clear || !inputs->imu_stable) {
        return COMPANION_SAFETY_LIMITED;
    }
    return COMPANION_SAFETY_ACTIVE;
}

static bool companion_safety_non_stop_permitted(companion_safety_state_t state) {
    return (state == COMPANION_SAFETY_ACTIVE) || (state == COMPANION_SAFETY_LIMITED);
}

companion_safety_result_t
companion_safety_arbitrate(const companion_request_t *request,
                           companion_validation_context_t *validation_context,
                           const companion_safety_inputs_t *inputs) {
    companion_result_t validation_result;
    companion_validation_context_t candidate_validation_context;
    companion_safety_state_t state;
    companion_decision_context_t decision = {0U, COMPANION_ROLE_UNKNOWN, 0U};
    companion_intent_t intent = COMPANION_INTENT_COUNT;
    bool request_is_stop;

    if (request != NULL) {
        decision.request_id = request->request_id;
        intent = request->intent;
    }
    if (inputs == NULL) {
        return companion_safety_result(false, false, false, COMPANION_SAFETY_SAFE_IDLE,
                                       COMPANION_REASON_SAFETY_REJECTED, &decision);
    }
    if (request == NULL) {
        decision.request_id = inputs->decision.request_id;
    }
    decision.actor_role = inputs->decision.actor_role;
    decision.evaluated_at_ms = inputs->decision.evaluated_at_ms;
    request_is_stop = intent == COMPANION_INTENT_STOP;
    state = companion_safety_current_state(inputs);
    if (validation_context == NULL) {
        validation_result = companion_validate_request(request, NULL);
    } else {
        candidate_validation_context = *validation_context;
        validation_result = companion_validate_request(request, &candidate_validation_context);
    }
    if (!validation_result.accepted) {
        return companion_safety_result(false, false, companion_safety_non_stop_permitted(state),
                                       state, validation_result.reason, &decision);
    }
    if (inputs->stop_requested || request_is_stop) {
        if (request_is_stop && (validation_context != NULL)) {
            *validation_context = candidate_validation_context;
        }
        return companion_safety_result(
            request_is_stop, request_is_stop, false, COMPANION_SAFETY_EMERGENCY_STOP,
            request_is_stop ? COMPANION_REASON_OK : COMPANION_REASON_SAFETY_REJECTED, &decision);
    }
    if ((state == COMPANION_SAFETY_EMERGENCY_STOP) || (state == COMPANION_SAFETY_SAFE_IDLE)) {
        return companion_safety_result(false, false, false, state, COMPANION_REASON_SAFETY_REJECTED,
                                       &decision);
    }
    if (companion_is_motion_intent(intent) && (state == COMPANION_SAFETY_LIMITED)) {
        return companion_safety_result(false, false, true, COMPANION_SAFETY_LIMITED,
                                       COMPANION_REASON_SAFETY_REJECTED, &decision);
    }
    if ((intent == COMPANION_INTENT_PHOTO_REQUEST) &&
        (inputs->camera_privacy_state != COMPANION_PHYSICAL_RESOURCE_ENABLED)) {
        return companion_safety_result(false, false, companion_safety_non_stop_permitted(state),
                                       state, COMPANION_REASON_PRIVACY_DISABLED, &decision);
    }
    if (validation_context != NULL) {
        *validation_context = candidate_validation_context;
    }
    return companion_safety_result(true, true, companion_safety_non_stop_permitted(state), state,
                                   COMPANION_REASON_OK, &decision);
}

companion_safety_result_t companion_safety_allow_resource(const companion_safety_inputs_t *inputs,
                                                          bool requires_camera,
                                                          bool requires_microphone) {
    companion_safety_state_t state;

    if (inputs == NULL) {
        return companion_safety_result(false, false, false, COMPANION_SAFETY_SAFE_IDLE,
                                       COMPANION_REASON_PRIVACY_DISABLED, NULL);
    }
    state = companion_safety_current_state(inputs);
    if (!companion_safety_non_stop_permitted(state)) {
        return companion_safety_result(false, false, false, state, COMPANION_REASON_SAFETY_REJECTED,
                                       &inputs->decision);
    }
    if ((requires_camera &&
         (inputs->camera_privacy_state != COMPANION_PHYSICAL_RESOURCE_ENABLED)) ||
        (requires_microphone &&
         (inputs->microphone_privacy_state != COMPANION_PHYSICAL_RESOURCE_ENABLED))) {
        return companion_safety_result(false, false, companion_safety_non_stop_permitted(state),
                                       state, COMPANION_REASON_PRIVACY_DISABLED, &inputs->decision);
    }
    return companion_safety_result(true, true, true, state, COMPANION_REASON_OK, &inputs->decision);
}
