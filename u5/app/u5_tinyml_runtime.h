#ifndef COMPANION_U5_TINYML_RUNTIME_H
#define COMPANION_U5_TINYML_RUNTIME_H

#include "u5_tinyml_model.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    COMPANION_U5_TINYML_CLASS_NEUTRAL = 0,
    COMPANION_U5_TINYML_CLASS_POSITIVE,
    COMPANION_U5_TINYML_CLASS_CONCERNED,
    COMPANION_U5_TINYML_CLASS_LISTENING,
} companion_u5_tinyml_class_t;

typedef struct {
    int8_t features[COMPANION_U5_TINYML_INPUT_COUNT];
} companion_u5_tinyml_input_t;

typedef struct {
    bool valid;
    bool saturated;
    uint16_t confidence;
    companion_u5_tinyml_class_t class_id;
    int16_t logits[COMPANION_U5_TINYML_CLASS_COUNT];
} companion_u5_tinyml_result_t;

/* Validates the fixed-shape input without touching hardware or allocating. */
bool companion_u5_tinyml_validate_input(const companion_u5_tinyml_input_t *input);

/*
 * Runs one complete int8 dense -> ReLU -> dense forward pass. The model and
 * all intermediate buffers are bounded; no heap, floating point, I/O or ISR
 * calls are permitted. A false return leaves a fail-closed invalid result.
 */
bool companion_u5_tinyml_infer(const companion_u5_tinyml_input_t *input,
                               companion_u5_tinyml_result_t *result);

/* Runs the same bounded forward pass against one explicitly supplied immutable
 * model. Callers that affect product state must first require
 * companion_u5_tinyml_model_runtime_eligible(model). */
bool companion_u5_tinyml_infer_with_model(const companion_u5_tinyml_model_info_t *model,
                                          const companion_u5_tinyml_input_t *input,
                                          companion_u5_tinyml_result_t *result);

#endif
