#include "behavior_policy.h"

#include "companion_contracts.h"

#include <stddef.h>

#define COMPANION_QUIET_START_MINUTES 1350U
#define COMPANION_QUIET_END_MINUTES 480U
#define COMPANION_ENVIRONMENT_COOLDOWN_MS 7200000U
#define COMPANION_PROACTIVE_RESPONSE_WINDOW_MS 20000U

typedef struct {
    uint32_t now_ms;
    uint32_t then_ms;
    uint32_t interval_ms;
} companion_elapsed_check_t;

typedef enum {
    COMPANION_ELAPSED_AMBIGUOUS = 0,
    COMPANION_ELAPSED_BEFORE_INTERVAL,
    COMPANION_ELAPSED_REACHED
} companion_elapsed_state_t;

static companion_behavior_result_t result(bool allowed, companion_behavior_reason_t reason,
                                          companion_activity_t activity,
                                          const companion_decision_context_t *decision) {
    companion_behavior_result_t policy_result = {
        .allowed = allowed,
        .side_effect_allowed = allowed,
        .reason = reason,
        .activity = activity,
        .audit =
            {
                .request_id = decision != NULL ? decision->request_id : 0U,
                .actor_role = decision != NULL ? decision->actor_role : COMPANION_ROLE_UNKNOWN,
                .decision = allowed ? COMPANION_DECISION_ACCEPTED : COMPANION_DECISION_REJECTED,
                .event_timestamp_ms = decision != NULL ? decision->evaluated_at_ms : 0U,
            },
    };
    return policy_result;
}

static bool quiet(const companion_behavior_context_t *context) {
    return (context->local_minutes >= COMPANION_QUIET_START_MINUTES) ||
           (context->local_minutes < COMPANION_QUIET_END_MINUTES);
}

static bool activity_valid(companion_activity_t activity) {
    return (activity >= COMPANION_ACTIVITY_LOW) && (activity <= COMPANION_ACTIVITY_HIGH);
}

static companion_behavior_result_t validate_context(const companion_behavior_context_t *context,
                                                    const companion_decision_context_t *decision) {
    if ((context == NULL) || (context->local_minutes >= 1440U)) {
        return result(false, COMPANION_BEHAVIOR_INVALID_CONTEXT, COMPANION_ACTIVITY_COUNT,
                      decision);
    }
    if (!activity_valid(context->activity)) {
        return result(false, COMPANION_BEHAVIOR_INVALID_CONTEXT, COMPANION_ACTIVITY_COUNT,
                      decision);
    }
    return result(true, COMPANION_BEHAVIOR_ALLOWED, context->activity, decision);
}

static companion_elapsed_state_t elapsed_state(companion_elapsed_check_t check) {
    uint32_t elapsed = check.now_ms - check.then_ms;

    if (elapsed >= COMPANION_MAX_MONOTONIC_INTERVAL_MS) {
        return COMPANION_ELAPSED_AMBIGUOUS;
    }
    if (elapsed < check.interval_ms) {
        return COMPANION_ELAPSED_BEFORE_INTERVAL;
    }
    return COMPANION_ELAPSED_REACHED;
}

companion_behavior_result_t
companion_behavior_allow_proactive(const companion_behavior_context_t *context,
                                   companion_proactive_trigger_t trigger) {
    const companion_decision_context_t *decision = context != NULL ? &context->decision : NULL;
    companion_behavior_result_t context_result = validate_context(context, decision);

    if (!context_result.allowed) {
        return context_result;
    }
    if ((uint32_t)trigger >= (uint32_t)COMPANION_PROACTIVE_TRIGGER_COUNT) {
        return result(false, COMPANION_BEHAVIOR_SUPPRESS_TRIGGER, context->activity, decision);
    }
    if (context->activity == COMPANION_ACTIVITY_LOW) {
        return result(false, COMPANION_BEHAVIOR_SUPPRESS_ACTIVITY_LOW, context->activity, decision);
    }
    if (quiet(context)) {
        return result(false, COMPANION_BEHAVIOR_SUPPRESS_QUIET_HOURS, context->activity, decision);
    }
    if ((trigger == COMPANION_PROACTIVE_TRIGGER_SCHEDULED) &&
        (context->activity != COMPANION_ACTIVITY_HIGH)) {
        return result(false, COMPANION_BEHAVIOR_SUPPRESS_TRIGGER, context->activity, decision);
    }
    return result(true, COMPANION_BEHAVIOR_ALLOWED, context->activity, decision);
}

companion_behavior_result_t
companion_behavior_allow_speech(const companion_behavior_context_t *context,
                                bool administrator_request, bool safety_or_environment_alert) {
    const companion_decision_context_t *decision = context != NULL ? &context->decision : NULL;
    companion_behavior_result_t context_result = validate_context(context, decision);

    if (!context_result.allowed) {
        return context_result;
    }
    if (quiet(context) && !administrator_request && !safety_or_environment_alert) {
        return result(false, COMPANION_BEHAVIOR_SUPPRESS_QUIET_HOURS, context->activity, decision);
    }
    return result(true, COMPANION_BEHAVIOR_ALLOWED, context->activity, decision);
}

companion_behavior_result_t
companion_behavior_allow_environment_reminder(const companion_behavior_context_t *context,
                                              companion_environment_alert_t alert,
                                              uint32_t now_ms) {
    companion_decision_context_t decision = {0U, COMPANION_ROLE_UNKNOWN, now_ms};
    companion_behavior_result_t context_result;

    if (context != NULL) {
        decision.request_id = context->decision.request_id;
        decision.actor_role = context->decision.actor_role;
    }
    context_result = validate_context(context, &decision);

    if (!context_result.allowed) {
        return context_result;
    }
    if ((uint32_t)alert >= (uint32_t)COMPANION_ENVIRONMENT_ALERT_COUNT) {
        return result(false, COMPANION_BEHAVIOR_SUPPRESS_UNKNOWN_ALERT, context->activity,
                      &decision);
    }
    if (context->environment_reminder_spoken[alert] &&
        (elapsed_state((companion_elapsed_check_t){
             now_ms, context->last_environment_reminder_ms[alert],
             COMPANION_ENVIRONMENT_COOLDOWN_MS}) != COMPANION_ELAPSED_REACHED)) {
        return result(false, COMPANION_BEHAVIOR_SUPPRESS_COOLDOWN, context->activity, &decision);
    }
    return result(true, COMPANION_BEHAVIOR_ALLOWED, context->activity, &decision);
}

companion_behavior_result_t
companion_behavior_allow_proactive_response(const companion_behavior_context_t *context,
                                            uint32_t now_ms) {
    companion_decision_context_t decision = {0U, COMPANION_ROLE_UNKNOWN, now_ms};
    companion_behavior_result_t context_result;
    uint32_t elapsed;

    if (context != NULL) {
        decision.request_id = context->decision.request_id;
        decision.actor_role = context->decision.actor_role;
    }
    context_result = validate_context(context, &decision);
    if (!context_result.allowed) {
        return context_result;
    }
    if (context->activity == COMPANION_ACTIVITY_LOW) {
        return result(false, COMPANION_BEHAVIOR_SUPPRESS_ACTIVITY_LOW, context->activity,
                      &decision);
    }
    if (!context->proactive_active) {
        return result(false, COMPANION_BEHAVIOR_SUPPRESS_PROACTIVE_INACTIVE, context->activity,
                      &decision);
    }
    elapsed = now_ms - context->proactive_started_ms;
    if (elapsed >= COMPANION_MAX_MONOTONIC_INTERVAL_MS) {
        return result(false, COMPANION_BEHAVIOR_SUPPRESS_PROACTIVE_EXPIRED, context->activity,
                      &decision);
    }
    if (elapsed < COMPANION_PROACTIVE_RESPONSE_WINDOW_MS) {
        return result(true, COMPANION_BEHAVIOR_ALLOWED, context->activity, &decision);
    }
    return result(false, COMPANION_BEHAVIOR_SUPPRESS_PROACTIVE_EXPIRED, context->activity,
                  &decision);
}
