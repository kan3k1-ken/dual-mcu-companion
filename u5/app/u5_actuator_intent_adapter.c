#include "u5_actuator_intent_adapter.h"

#include "intent_service.h"

#include <stddef.h>

static bool map_intent(companion_intent_t intent, companion_u5_gait_t *gait) {
    if (gait == NULL)
        return false;
    switch (intent) {
    case COMPANION_INTENT_MOVE_LINEAR:
        *gait = COMPANION_U5_GAIT_FORWARD;
        return true;
    case COMPANION_INTENT_TURN:
        *gait = COMPANION_U5_GAIT_TURN_LEFT;
        return true;
    case COMPANION_INTENT_DANCE:
        *gait = COMPANION_U5_GAIT_FORWARD;
        return true;
    case COMPANION_INTENT_STOP:
        *gait = COMPANION_U5_GAIT_STOP;
        return true;
    default:
        return false;
    }
}

static bool map_movement(const companion_uart_movement_frame_t *movement,
                         companion_intent_t *intent, companion_u5_gait_t *gait) {
    if (movement == NULL || intent == NULL || gait == NULL) {
        return false;
    }
    switch (movement->direction) {
    case COMPANION_UART_MOVEMENT_STOP:
        *intent = COMPANION_INTENT_STOP;
        *gait = COMPANION_U5_GAIT_STOP;
        return true;
    case COMPANION_UART_MOVEMENT_FORWARD:
        *intent = COMPANION_INTENT_MOVE_LINEAR;
        *gait = COMPANION_U5_GAIT_FORWARD;
        return true;
    case COMPANION_UART_MOVEMENT_BACKWARD:
        *intent = COMPANION_INTENT_MOVE_LINEAR;
        *gait = COMPANION_U5_GAIT_BACKWARD;
        return true;
    case COMPANION_UART_MOVEMENT_TURN_LEFT:
        *intent = COMPANION_INTENT_TURN;
        *gait = COMPANION_U5_GAIT_TURN_LEFT;
        return true;
    case COMPANION_UART_MOVEMENT_TURN_RIGHT:
        *intent = COMPANION_INTENT_TURN;
        *gait = COMPANION_U5_GAIT_TURN_RIGHT;
        return true;
    default:
        return false;
    }
}

bool companion_u5_actuator_intent_adapter_init(companion_u5_actuator_intent_adapter_t *adapter,
                                               companion_u5_actuator_runtime_t *actuator,
                                               companion_validation_context_t *validation,
                                               companion_safety_inputs_t *safety) {
    if (adapter == NULL || actuator == NULL || validation == NULL || safety == NULL ||
        !actuator->initialized)
        return false;
    *adapter = (companion_u5_actuator_intent_adapter_t){
        .actuator = actuator,
        .validation = validation,
        .safety = safety,
        .initialized = true,
    };
    return true;
}

bool companion_u5_actuator_intent_adapter_process(companion_u5_actuator_intent_adapter_t *adapter,
                                                  const uint8_t *intent_bytes, size_t intent_length,
                                                  uint32_t now_ms, uint8_t *decision_bytes,
                                                  size_t decision_capacity,
                                                  companion_safety_result_t *result) {
    companion_uart_frame_t frame;
    companion_u5_gait_t gait;
    size_t decision_size;
    if (adapter == NULL || !adapter->initialized || intent_bytes == NULL ||
        decision_bytes == NULL || result == NULL)
        return false;
    adapter->validation->now_ms = now_ms;
    decision_size = companion_u5_intent_service_process(intent_bytes, intent_length,
                                                        adapter->validation, adapter->safety,
                                                        decision_bytes, decision_capacity, result);
    if (decision_size != COMPANION_UART_DECISION_FRAME_SIZE || !result->accepted)
        return false;
    if (companion_uart_decode_intent(intent_bytes, intent_length, &frame) != COMPANION_UART_OK ||
        !map_intent(frame.intent, &gait))
        return false;
    return companion_u5_actuator_start_gait(adapter->actuator, gait, now_ms);
}

bool companion_u5_actuator_intent_adapter_process_with_gait(
    companion_u5_actuator_intent_adapter_t *adapter, const uint8_t *intent_bytes,
    size_t intent_length, uint32_t now_ms, companion_u5_gait_t gait,
    const companion_u5_gait_parameters_t *parameters, uint8_t *decision_bytes,
    size_t decision_capacity, companion_safety_result_t *result) {
    size_t decision_size;
    if (adapter == NULL || !adapter->initialized || intent_bytes == NULL || parameters == NULL ||
        decision_bytes == NULL || result == NULL || gait < COMPANION_U5_GAIT_STOP ||
        gait > COMPANION_U5_GAIT_TURN_RIGHT)
        return false;
    adapter->validation->now_ms = now_ms;
    decision_size = companion_u5_intent_service_process(intent_bytes, intent_length,
                                                        adapter->validation, adapter->safety,
                                                        decision_bytes, decision_capacity, result);
    if (decision_size != COMPANION_UART_DECISION_FRAME_SIZE || !result->accepted)
        return false;
    return companion_u5_actuator_start_gait_with_parameters(adapter->actuator, gait, parameters,
                                                            now_ms);
}

bool companion_u5_actuator_intent_adapter_process_movement(
    companion_u5_actuator_intent_adapter_t *adapter, const uint8_t *movement_bytes,
    size_t movement_length, uint32_t now_ms, uint8_t *decision_bytes, size_t decision_capacity,
    companion_safety_result_t *result) {
    companion_uart_movement_frame_t movement;
    companion_uart_frame_t intent;
    companion_u5_gait_t gait;
    companion_intent_t intent_kind;
    companion_u5_gait_parameters_t parameters;
    uint8_t intent_bytes[COMPANION_UART_INTENT_FRAME_SIZE];
    size_t decision_size;

    if (adapter == NULL || !adapter->initialized || movement_bytes == NULL ||
        decision_bytes == NULL || result == NULL ||
        companion_uart_decode_movement(movement_bytes, movement_length, &movement) !=
            COMPANION_UART_OK ||
        !map_movement(&movement, &intent_kind, &gait)) {
        return false;
    }
    intent = (companion_uart_frame_t){
        .type = COMPANION_UART_FRAME_INTENT,
        .sequence = movement.sequence,
        .deadline_ms = movement.deadline_ms,
        .request_id = movement.request_id,
        .intent = intent_kind,
    };
    if (companion_uart_encode_intent(&intent, intent_bytes, sizeof(intent_bytes)) == 0U) {
        return false;
    }
    adapter->validation->now_ms = now_ms;
    decision_size = companion_u5_intent_service_process(intent_bytes, sizeof(intent_bytes),
                                                        adapter->validation, adapter->safety,
                                                        decision_bytes, decision_capacity, result);
    if (decision_size != COMPANION_UART_DECISION_FRAME_SIZE || !result->accepted) {
        return false;
    }
    parameters = (companion_u5_gait_parameters_t){
        .phase_period_ms = movement.phase_period_ms,
        .step_height_deg = movement.step_height_deg,
        .stride_deg = movement.stride_deg,
    };
    return companion_u5_actuator_start_gait_with_parameters(adapter->actuator, gait, &parameters,
                                                            now_ms);
}
