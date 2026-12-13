#include "s3_u5_affect_context.h"

#include <stddef.h>

#define COMPANION_S3_U5_AFFECT_SEQUENCE_FORWARD_LIMIT (UINT32_MAX / 2U)
#define COMPANION_S3_U5_AFFECT_MAX_MONOTONIC_INTERVAL (UINT32_MAX / 2U)

static bool context_is_current(const companion_s3_u5_affect_context_t *context, uint32_t now_ms) {
    const uint32_t elapsed = now_ms - context->received_at_ms;

    return elapsed < COMPANION_S3_U5_AFFECT_MAX_MONOTONIC_INTERVAL &&
           elapsed <= context->latest.ttl_ms;
}

static bool sequence_is_newer(uint32_t candidate, uint32_t previous) {
    const uint32_t delta = candidate - previous;

    return delta != 0U && delta <= COMPANION_S3_U5_AFFECT_SEQUENCE_FORWARD_LIMIT;
}

static companion_s3_dialogue_affect_t
affect_for(const companion_uart_affect_context_frame_t *frame) {
    if (frame->valence <= -300) {
        return COMPANION_S3_DIALOGUE_AFFECT_CONCERNED;
    }
    if (frame->valence >= 300) {
        return COMPANION_S3_DIALOGUE_AFFECT_POSITIVE;
    }
    if (frame->arousal >= 750U) {
        return COMPANION_S3_DIALOGUE_AFFECT_CAUTIOUS;
    }
    return COMPANION_S3_DIALOGUE_AFFECT_CALM;
}

static companion_s3_dialogue_style_t style_for(const companion_uart_affect_context_frame_t *frame) {
    if (frame->valence <= -300) {
        return frame->relationship_band == COMPANION_UART_RELATIONSHIP_TRUSTED
                   ? COMPANION_S3_DIALOGUE_STYLE_GENTLE
                   : COMPANION_S3_DIALOGUE_STYLE_QUIET;
    }
    if (frame->valence >= 300 && frame->relationship_band == COMPANION_UART_RELATIONSHIP_TRUSTED) {
        return COMPANION_S3_DIALOGUE_STYLE_WARM;
    }
    return COMPANION_S3_DIALOGUE_STYLE_NEUTRAL;
}

void companion_s3_u5_affect_context_init(companion_s3_u5_affect_context_t *context) {
    if (context != NULL) {
        *context = (companion_s3_u5_affect_context_t){0};
    }
}

bool companion_s3_u5_affect_context_accept(companion_s3_u5_affect_context_t *context,
                                           const companion_uart_affect_context_frame_t *frame,
                                           uint32_t now_ms) {
    uint8_t encoded[COMPANION_UART_AFFECT_CONTEXT_FRAME_SIZE];

    if (context == NULL || frame == NULL ||
        frame->flags !=
            (COMPANION_UART_AFFECT_CONTEXT_VALID | COMPANION_UART_AFFECT_CONTEXT_FRESH) ||
        companion_uart_encode_affect_context(frame, encoded, sizeof(encoded)) != sizeof(encoded) ||
        (context->present && !sequence_is_newer(frame->sequence, context->latest.sequence))) {
        return false;
    }
    context->latest = *frame;
    context->received_at_ms = now_ms;
    context->present = true;
    return true;
}

bool companion_s3_u5_affect_context_project(
    const companion_s3_u5_affect_context_t *context, uint32_t now_ms,
    companion_s3_offline_dialogue_projection_t *projection) {
    if (projection == NULL) {
        return false;
    }
    *projection = (companion_s3_offline_dialogue_projection_t){0};
    if (context == NULL || !context->present || !context_is_current(context, now_ms)) {
        return false;
    }
    *projection = (companion_s3_offline_dialogue_projection_t){
        .valid = true,
        .timestamp_ms = context->received_at_ms,
        .ttl_ms = context->latest.ttl_ms,
        .affect = affect_for(&context->latest),
        .style = style_for(&context->latest),
    };
    return true;
}
