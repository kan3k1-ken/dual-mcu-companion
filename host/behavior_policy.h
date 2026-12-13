#ifndef COMPANION_BEHAVIOR_POLICY_H
#define COMPANION_BEHAVIOR_POLICY_H

#include <stdbool.h>
#include <stdint.h>

#include "companion_contracts.h"

typedef enum {
    COMPANION_ACTIVITY_LOW = 0,
    COMPANION_ACTIVITY_BALANCED,
    COMPANION_ACTIVITY_HIGH,
    COMPANION_ACTIVITY_COUNT
} companion_activity_t;

typedef enum {
    COMPANION_PROACTIVE_TRIGGER_EMOTION_CUE = 0,
    COMPANION_PROACTIVE_TRIGGER_ENVIRONMENT_ALERT,
    COMPANION_PROACTIVE_TRIGGER_INTERACTION_GAP,
    COMPANION_PROACTIVE_TRIGGER_SCHEDULED,
    COMPANION_PROACTIVE_TRIGGER_COUNT
} companion_proactive_trigger_t;

typedef enum {
    COMPANION_ENVIRONMENT_ALERT_TEMPERATURE_LOW = 0,
    COMPANION_ENVIRONMENT_ALERT_TEMPERATURE_HIGH,
    COMPANION_ENVIRONMENT_ALERT_HUMIDITY_LOW,
    COMPANION_ENVIRONMENT_ALERT_HUMIDITY_HIGH,
    COMPANION_ENVIRONMENT_ALERT_COUNT
} companion_environment_alert_t;

typedef enum {
    COMPANION_BEHAVIOR_ALLOWED = 0,
    COMPANION_BEHAVIOR_SUPPRESSED,
    COMPANION_BEHAVIOR_INVALID_CONTEXT,
    COMPANION_BEHAVIOR_SUPPRESS_ACTIVITY_LOW,
    COMPANION_BEHAVIOR_SUPPRESS_QUIET_HOURS,
    COMPANION_BEHAVIOR_SUPPRESS_TRIGGER,
    COMPANION_BEHAVIOR_SUPPRESS_PROACTIVE_INACTIVE,
    COMPANION_BEHAVIOR_SUPPRESS_PROACTIVE_EXPIRED,
    COMPANION_BEHAVIOR_SUPPRESS_COOLDOWN,
    COMPANION_BEHAVIOR_SUPPRESS_UNKNOWN_ALERT
} companion_behavior_reason_t;

typedef struct {
    bool allowed;
    bool side_effect_allowed;
    companion_behavior_reason_t reason;
    companion_activity_t activity;
    companion_audit_t audit;
} companion_behavior_result_t;

typedef struct {
    companion_activity_t activity;
    uint16_t local_minutes;
    bool environment_reminder_spoken[COMPANION_ENVIRONMENT_ALERT_COUNT];
    uint32_t last_environment_reminder_ms[COMPANION_ENVIRONMENT_ALERT_COUNT];
    bool proactive_active;
    uint32_t proactive_started_ms;
    companion_decision_context_t decision;
} companion_behavior_context_t;

/**
 * Owner: behavior policy; caller owns and serializes the immutable snapshot. Valid input is a
 * policy context and one declared trigger. Return/error: stable allow/suppress reason, the
 * evaluated activity state, and an audit record containing the decision identity and evaluated
 * time; invalid context reports COMPANION_ACTIVITY_COUNT. No state is modified and no I/O,
 * allocation, or blocking occurs. Call context: task, callback, or host-test; not an ISR.
 */
companion_behavior_result_t
companion_behavior_allow_proactive(const companion_behavior_context_t *context,
                                   companion_proactive_trigger_t trigger);

/**
 * Owner: behavior policy; caller supplies an immutable valid policy snapshot. Quiet hours suppress
 * speech except administrator requests and safety/environment alerts. Return/error: the result
 * reports the evaluated activity, audit record, and whether the caller may perform the speech side
 * effect; invalid context fails closed. Call context: task, callback, or host-test; not an ISR.
 * Blocking/timeout: none.
 */
companion_behavior_result_t
companion_behavior_allow_speech(const companion_behavior_context_t *context,
                                bool administrator_request, bool safety_or_environment_alert);

/**
 * Owner: behavior policy; caller supplies an immutable valid policy snapshot, a declared alert,
 * and the current monotonic timestamp. Return/error: evaluates one alert class's spoken-reminder
 * cooldown with a stable reason and audit evaluated at now_ms; invalid context, alert, or
 * ambiguous elapsed time fails closed. The caller records an allowed reminder in its own state
 * after this pure decision. Call context: task, callback, or host-test; not an ISR.
 * Blocking/timeout: none.
 */
companion_behavior_result_t
companion_behavior_allow_environment_reminder(const companion_behavior_context_t *context,
                                              companion_environment_alert_t alert, uint32_t now_ms);

/**
 * Owner: behavior policy; caller supplies an immutable valid policy snapshot and current monotonic
 * timestamp. Return/error: reports whether a balanced/high proactive interaction is within its
 * 20-second response window with audit evaluated at now_ms; inactive, expired, ambiguous, or
 * invalid state fails closed with a stable reason. Call context: task, callback, or host-test;
 * not an ISR. Blocking/timeout: none.
 */
companion_behavior_result_t
companion_behavior_allow_proactive_response(const companion_behavior_context_t *context,
                                            uint32_t now_ms);

#endif
