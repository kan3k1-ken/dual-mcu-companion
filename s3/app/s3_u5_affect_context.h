#ifndef COMPANION_S3_U5_AFFECT_CONTEXT_H
#define COMPANION_S3_U5_AFFECT_CONTEXT_H

#include "offline_dialogue.h"
#include "uart_protocol.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    companion_uart_affect_context_frame_t latest;
    uint32_t received_at_ms;
    bool present;
} companion_s3_u5_affect_context_t;

/* Initializes the S3-side cache without any identity, raw biometric, role or
 * action state. */
void companion_s3_u5_affect_context_init(companion_s3_u5_affect_context_t *context);

/* Admits one CRC-decoded U5 advisory context only if it is structurally valid
 * and newer than the cached frame. Freshness starts at S3 receipt time because
 * the U5 and S3 monotonic clocks are independent. */
bool companion_s3_u5_affect_context_accept(companion_s3_u5_affect_context_t *context,
                                           const companion_uart_affect_context_frame_t *frame,
                                           uint32_t now_ms);

/* Builds a minimal S3 dialogue projection. The projection intentionally
 * excludes user identity, name, role, profile keys, permissions and intent. */
bool companion_s3_u5_affect_context_project(const companion_s3_u5_affect_context_t *context,
                                            uint32_t now_ms,
                                            companion_s3_offline_dialogue_projection_t *projection);

#endif
