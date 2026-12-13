#include "intent_service.h"

size_t companion_u5_intent_service_process(const uint8_t *intent_bytes, size_t intent_length,
                                           companion_validation_context_t *validation_context,
                                           const companion_safety_inputs_t *safety_inputs,
                                           uint8_t *decision_bytes, size_t decision_capacity,
                                           companion_safety_result_t *result) {
    return companion_dual_board_process_intent(intent_bytes, intent_length, validation_context,
                                               safety_inputs, decision_bytes, decision_capacity,
                                               result);
}
