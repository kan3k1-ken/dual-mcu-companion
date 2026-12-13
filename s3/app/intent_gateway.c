#include "intent_gateway.h"

size_t companion_s3_intent_gateway_encode(companion_intent_t intent, uint32_t sequence,
                                          uint32_t deadline_ms, uint32_t request_id, uint8_t *bytes,
                                          size_t bytes_capacity) {
    companion_uart_frame_t frame;

    frame.type = COMPANION_UART_FRAME_INTENT;
    frame.sequence = sequence;
    frame.deadline_ms = deadline_ms;
    frame.request_id = request_id;
    frame.intent = intent;
    return companion_uart_encode_intent(&frame, bytes, bytes_capacity);
}
