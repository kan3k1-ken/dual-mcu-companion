#ifndef COMPANION_SAFETY_AUTHORITY_H
#define COMPANION_SAFETY_AUTHORITY_H

#include "companion_contracts.h"

typedef enum {
    COMPANION_SAFETY_SAFE_IDLE = 0,
    COMPANION_SAFETY_ACTIVE,
    COMPANION_SAFETY_LIMITED,
    COMPANION_SAFETY_EMERGENCY_STOP
} companion_safety_state_t;

typedef enum {
    COMPANION_PHYSICAL_RESOURCE_UNKNOWN = 0,
    COMPANION_PHYSICAL_RESOURCE_DISABLED,
    COMPANION_PHYSICAL_RESOURCE_ENABLED
} companion_physical_resource_state_t;

typedef struct {
    bool heartbeat_present;
    bool power_ok;
    bool tof_clear;
    bool imu_stable;
    bool stop_requested;
    companion_physical_resource_state_t camera_privacy_state;
    companion_physical_resource_state_t microphone_privacy_state;
    companion_decision_context_t decision;
} companion_safety_inputs_t;

typedef struct {
    bool accepted;
    bool side_effect_allowed;
    bool non_stop_action_permitted;
    companion_safety_state_t state;
    companion_reason_t reason;
    companion_audit_t audit;
} companion_safety_result_t;

/**
 * Owner: safety authority; caller serializes validation_context access.
 * Valid input: a request and validation context accepted by companion_validate_request, plus
 * current physical safety inputs and decision identity. Invalid contract input is rejected without
 * advancing replay state. Arbitration validates against a candidate context and commits replay
 * state only when the final action decision is accepted; later safety or privacy rejection leaves
 * the caller's context unchanged. Return/error: accepted indicates the requested intent may proceed;
 * side_effect_allowed indicates whether that intent may cause its declared effect;
 * non_stop_action_permitted describes whether the current safety state permits any non-STOP
 * action. The result audit uses the request ID, actor, and evaluated time from the decision;
 * when request is NULL, it retains the supplied decision request ID as the invalid-input
 * correlation identity.
 * No I/O, allocation, blocking, or hardware access occurs. Call context: task, callback, or
 * host-test; not an ISR.
 */
companion_safety_result_t
companion_safety_arbitrate(const companion_request_t *request,
                           companion_validation_context_t *validation_context,
                           const companion_safety_inputs_t *inputs);

/**
 * Owner: safety authority. Valid input: current physical safety inputs and the resource
 * requirements and decision identity for a pending action. Unknown or disabled physical privacy
 * state rejects the dependent action. Return/error: result is deterministic, includes the supplied
 * decision identity and evaluated time in its audit, and performs no side effect. Call context:
 * task, callback, or host-test; not an ISR. Blocking/timeout: none.
 */
companion_safety_result_t companion_safety_allow_resource(const companion_safety_inputs_t *inputs,
                                                          bool requires_camera,
                                                          bool requires_microphone);

#endif
