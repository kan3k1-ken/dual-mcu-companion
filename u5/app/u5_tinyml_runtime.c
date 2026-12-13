#include "u5_tinyml_runtime.h"

#include <limits.h>
#include <stddef.h>

static int16_t clamp_i16(int32_t value, bool *saturated) {
    if (value > INT16_MAX) {
        *saturated = true;
        return INT16_MAX;
    }
    if (value < INT16_MIN) {
        *saturated = true;
        return INT16_MIN;
    }
    return (int16_t)value;
}

static int16_t relu_i16(int32_t value, bool *saturated) {
    if (value <= 0) {
        return 0;
    }
    if (value > INT16_MAX) {
        *saturated = true;
        return INT16_MAX;
    }
    return (int16_t)value;
}

bool companion_u5_tinyml_validate_input(const companion_u5_tinyml_input_t *input) {
    return input != NULL;
}

bool companion_u5_tinyml_infer_with_model(const companion_u5_tinyml_model_info_t *model,
                                          const companion_u5_tinyml_input_t *input,
                                          companion_u5_tinyml_result_t *result) {
    int16_t hidden[COMPANION_U5_TINYML_HIDDEN_COUNT];
    bool saturated = false;
    uint8_t best = 0U;
    int16_t best_logit;
    int16_t second_logit = INT16_MIN;
    size_t row;
    size_t column;

    if (result == NULL) {
        return false;
    }
    *result = (companion_u5_tinyml_result_t){0};
    if (!companion_u5_tinyml_validate_input(input)) {
        return false;
    }

    if (!companion_u5_tinyml_model_metadata_valid(model)) {
        return false;
    }

    for (row = 0U; row < model->hidden_count; ++row) {
        int32_t accumulator = model->hidden_bias[row];
        for (column = 0U; column < model->input_count; ++column) {
            accumulator +=
                (int32_t)input->features[column] * (int32_t)model->hidden_weights[row][column];
        }
        hidden[row] = relu_i16(accumulator / 127, &saturated);
    }

    best_logit = INT16_MIN;
    for (row = 0U; row < model->class_count; ++row) {
        int32_t accumulator = model->output_bias[row];
        for (column = 0U; column < model->hidden_count; ++column) {
            accumulator += (int32_t)hidden[column] * (int32_t)model->output_weights[row][column];
        }
        result->logits[row] = clamp_i16(accumulator, &saturated);
        if (result->logits[row] > best_logit) {
            second_logit = best_logit;
            best_logit = result->logits[row];
            best = (uint8_t)row;
        } else if (result->logits[row] > second_logit) {
            second_logit = result->logits[row];
        }
    }

    result->valid = true;
    result->saturated = saturated;
    result->class_id = (companion_u5_tinyml_class_t)best;
    if (second_logit < 0) {
        second_logit = 0;
    }
    result->confidence =
        (uint16_t)(best_logit > second_logit
                       ? (best_logit - second_logit > UINT16_MAX ? UINT16_MAX
                                                                 : best_logit - second_logit)
                       : 0);
    return true;
}

bool companion_u5_tinyml_infer(const companion_u5_tinyml_input_t *input,
                               companion_u5_tinyml_result_t *result) {
    return companion_u5_tinyml_infer_with_model(companion_u5_tinyml_model_info(), input, result);
}
