#include "dual_board_link.h"

#include <stddef.h>

size_t companion_dual_board_process_intent(const uint8_t *intent_bytes, size_t intent_length,
                                           companion_validation_context_t *validation_context,
                                           const companion_safety_inputs_t *safety_inputs,
                                           uint8_t *decision_bytes, size_t decision_capacity,
                                           companion_safety_result_t *result) {
    companion_uart_frame_t frame;
    companion_request_t request;
    companion_safety_result_t safety_result;
    companion_uart_decision_frame_t decision;

    if ((validation_context == NULL) || (safety_inputs == NULL) || (decision_bytes == NULL) ||
        (result == NULL) || (decision_capacity < COMPANION_UART_DECISION_FRAME_SIZE) ||
        (companion_uart_decode_intent(intent_bytes, intent_length, &frame) != COMPANION_UART_OK)) {
        return 0U;
    }

    request.version = COMPANION_PROTOCOL_VERSION;
    request.sequence = frame.sequence;
    request.deadline_ms = frame.deadline_ms;
    request.request_id = frame.request_id;
    request.intent = frame.intent;
    request.payload.kind = COMPANION_PAYLOAD_NONE;
    request.crc = companion_request_crc(&request);

    safety_result = companion_safety_arbitrate(&request, validation_context, safety_inputs);
    decision.sequence = frame.sequence;
    decision.request_id = frame.request_id;
    decision.accepted = safety_result.accepted;
    decision.reason = safety_result.reason;
    if (companion_uart_encode_decision(&decision, decision_bytes, decision_capacity) !=
        COMPANION_UART_DECISION_FRAME_SIZE) {
        return 0U;
    }

    *result = safety_result;
    return COMPANION_UART_DECISION_FRAME_SIZE;
}
