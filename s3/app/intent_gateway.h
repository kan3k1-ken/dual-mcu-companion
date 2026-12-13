#ifndef COMPANION_S3_INTENT_GATEWAY_H
#define COMPANION_S3_INTENT_GATEWAY_H

#include "uart_protocol.h"

#include <stddef.h>
#include <stdint.h>

/**
 * Owner: S3 high-level agent boundary; valid input is one declared companion intent plus
 * transport metadata and caller-owned output storage. Return/error: returns the fixed shared
 * intent-frame size on success or zero for an invalid intent, NULL output, or insufficient
 * capacity. The emitted payload is always COMPANION_PAYLOAD_NONE. Framing and CRC are delegated
 * to the shared UART encoder. No UART, GPIO, actuator, safety-disable, allocation, I/O, or blocking
 * occurs. Call context: task or host-test; not an ISR.
 */
size_t companion_s3_intent_gateway_encode(companion_intent_t intent, uint32_t sequence,
                                          uint32_t deadline_ms, uint32_t request_id, uint8_t *bytes,
                                          size_t bytes_capacity);

#endif
