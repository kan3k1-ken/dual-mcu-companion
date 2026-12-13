#ifndef COMPANION_S3_LOCAL_MODEL_GREEDY_DECODE_H
#define COMPANION_S3_LOCAL_MODEL_GREEDY_DECODE_H

#include "llm.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Runs the portable PLE decoder with caller-owned model bytes and bounded
 * scratch allocations. Output tokens are rendered as printable ASCII when
 * possible and as '?' otherwise; a target may replace this presentation with
 * a model-specific output vocabulary after the core decode has been verified. */
bool companion_s3_local_model_greedy_decode(Model *model, const uint16_t *prompt_tokens,
                                            size_t prompt_count, uint32_t max_output_tokens,
                                            uint32_t eos_output_token, char *output,
                                            size_t output_capacity, size_t *output_bytes,
                                            uint32_t *generated_tokens, uint32_t *peak_heap_bytes);

#endif
