#ifndef COMPANION_U5_INTENT_SERVICE_H
#define COMPANION_U5_INTENT_SERVICE_H

#include "dual_board_link.h"

#include <stddef.h>
#include <stdint.h>

/**
 * Owner: U5 intent task; caller serializes validation_context and supplies one current safety
 * snapshot. Valid input: one complete S3 intent frame and output storage meeting the shared
 * dual-board boundary requirements. Return/error: returns one U5 decision frame length or zero
 * when the shared boundary rejects framing or storage. This is a display- and transport-neutral
 * delegation point; it performs no UART, GPIO, allocation, I/O, blocking, or actuator action.
 * Call context: task or host-test; not an ISR. Blocking/timeout: none.
 */
size_t companion_u5_intent_service_process(const uint8_t *intent_bytes, size_t intent_length,
                                           companion_validation_context_t *validation_context,
                                           const companion_safety_inputs_t *safety_inputs,
                                           uint8_t *decision_bytes, size_t decision_capacity,
                                           companion_safety_result_t *result);

#endif
