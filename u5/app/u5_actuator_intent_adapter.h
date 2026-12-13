#ifndef COMPANION_U5_ACTUATOR_INTENT_ADAPTER_H
#define COMPANION_U5_ACTUATOR_INTENT_ADAPTER_H

#include "u5_actuator_runtime.h"
#include "dual_board_link.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    companion_u5_actuator_runtime_t *actuator;
    companion_validation_context_t *validation;
    companion_safety_inputs_t *safety;
    uint32_t next_time_ms;
    bool initialized;
} companion_u5_actuator_intent_adapter_t;

bool companion_u5_actuator_intent_adapter_init(companion_u5_actuator_intent_adapter_t *adapter,
                                               companion_u5_actuator_runtime_t *actuator,
                                               companion_validation_context_t *validation,
                                               companion_safety_inputs_t *safety);

bool companion_u5_actuator_intent_adapter_process(companion_u5_actuator_intent_adapter_t *adapter,
                                                  const uint8_t *intent_bytes, size_t intent_length,
                                                  uint32_t now_ms, uint8_t *decision_bytes,
                                                  size_t decision_capacity,
                                                  companion_safety_result_t *result);

/* Compatibility extension: the transport frame is still validated by the
 * shared contract, while a trusted caller supplies bounded gait parameters. */
bool companion_u5_actuator_intent_adapter_process_with_gait(
    companion_u5_actuator_intent_adapter_t *adapter, const uint8_t *intent_bytes,
    size_t intent_length, uint32_t now_ms, companion_u5_gait_t gait,
    const companion_u5_gait_parameters_t *parameters, uint8_t *decision_bytes,
    size_t decision_capacity, companion_safety_result_t *result);

/* Process a versioned movement frame. Safety arbitration is performed through
 * the existing high-level intent service before any gait is started. */
bool companion_u5_actuator_intent_adapter_process_movement(
    companion_u5_actuator_intent_adapter_t *adapter, const uint8_t *movement_bytes,
    size_t movement_length, uint32_t now_ms, uint8_t *decision_bytes, size_t decision_capacity,
    companion_safety_result_t *result);

#endif
