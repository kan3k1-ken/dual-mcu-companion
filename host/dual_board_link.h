#ifndef COMPANION_DUAL_BOARD_LINK_H
#define COMPANION_DUAL_BOARD_LINK_H

#include "safety_authority.h"
#include "uart_protocol.h"

#include <stddef.h>
#include <stdint.h>

/**
 * Owner: the hardware-free U5/S3 integration boundary; the caller serializes the validation
 * context and supplies a current safety snapshot. Valid input: one complete, CRC-valid S3 intent
 * frame, non-NULL contexts, and a decision buffer of at least COMPANION_UART_DECISION_FRAME_SIZE.
 * Return/error: returns the fixed decision-frame size after U5 arbitration, or zero when input
 * framing or required output storage is invalid. A returned decision contains no actuator command;
 * only the U5 arbitration result. Call context: task or host-test; not an ISR. Blocking/timeout:
 * none. This function performs no UART, GPIO, allocation, or board-specific access.
 */
size_t companion_dual_board_process_intent(const uint8_t *intent_bytes, size_t intent_length,
                                           companion_validation_context_t *validation_context,
                                           const companion_safety_inputs_t *safety_inputs,
                                           uint8_t *decision_bytes, size_t decision_capacity,
                                           companion_safety_result_t *result);

#endif
