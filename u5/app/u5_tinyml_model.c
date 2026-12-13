#include "u5_tinyml_model.h"

#include <stddef.h>

static bool sha256_string_valid(const char *value) {
    size_t index;

    if (value == NULL) {
        return false;
    }
    for (index = 0U; index < 64U; ++index) {
        const char character = value[index];
        if (!((character >= '0' && character <= '9') || (character >= 'a' && character <= 'f'))) {
            return false;
        }
    }
    return value[64] == '\0';
}

static bool nonempty_string(const char *value) { return value != NULL && value[0] != '\0'; }

static const int8_t
    hidden_weights[COMPANION_U5_TINYML_HIDDEN_COUNT][COMPANION_U5_TINYML_INPUT_COUNT] = {
        {1, 3, -3, -13, -7, -13, 0, 16},      {-5, -9, 7, 4, 1, -12, -1, 8},
        {-38, -4, -47, -15, -13, 6, -13, 1},  {-15, -12, -56, -18, 15, 18, -34, -22},
        {-13, -10, 14, -10, -6, 6, -7, -1},   {28, 61, -6, 55, 15, -18, -38, -58},
        {-52, 83, -28, 42, -13, -3, -37, 58}, {-15, -33, 25, 33, 108, 47, 35, -43},
};

static const int32_t hidden_bias[COMPANION_U5_TINYML_HIDDEN_COUNT] = {0, 0, 0, 0, 0, 0, 0, 0};

static const int8_t output_weights[COMPANION_U5_TINYML_CLASS_COUNT]
                                  [COMPANION_U5_TINYML_HIDDEN_COUNT] = {
                                      {-8, -3, 47, 65, -14, -60, -49, -27},
                                      {-6, -1, 8, -5, -5, -4, -69, 119},
                                      {-5, -4, -6, -22, -3, -37, 88, -68},
                                      {15, 8, -17, -7, -5, 86, 35, -28},
};

static const int32_t output_bias[COMPANION_U5_TINYML_CLASS_COUNT] = {7170, -5339, -691, -1140};

static const companion_u5_tinyml_model_info_t model = {
    .magic = COMPANION_U5_TINYML_MODEL_MAGIC,
    .revision = 1U,
    .input_count = COMPANION_U5_TINYML_INPUT_COUNT,
    .hidden_count = COMPANION_U5_TINYML_HIDDEN_COUNT,
    .class_count = COMPANION_U5_TINYML_CLASS_COUNT,
    .hidden_weights = hidden_weights,
    .hidden_bias = hidden_bias,
    .output_weights = output_weights,
    .output_bias = output_bias,
    .trained = true,
    .enabled = true,
    .development_only = true,
    .training_sample_count = 12U,
    .validation_sample_count = 0U,
    .validation_accuracy_per_mille = 0U,
    .validation_macro_recall_per_mille = 0U,
    .model_id = "companion-affect-bootstrap-v1",
    .artifact_sha256 = "1f8cc04fb5a4ffaa531732ce79202fe9bc5ec46f3cadaa73f964dea04b253285",
    .training_provenance =
        "data/u5_tinyml_bootstrap.csv;tools/train_u5_tinyml_model.py;12-reviewed-vectors",
    .training_data_sha256 = "bafb573881acdc2b90dac896233cd9c5a8c0b865aebcc6b8d8ea85bab58f01e6",
};

const companion_u5_tinyml_model_info_t *companion_u5_tinyml_model_info(void) { return &model; }

bool companion_u5_tinyml_model_metadata_valid(const companion_u5_tinyml_model_info_t *candidate) {
    if (candidate == NULL || candidate->magic != COMPANION_U5_TINYML_MODEL_MAGIC ||
        candidate->revision == 0U || candidate->input_count != COMPANION_U5_TINYML_INPUT_COUNT ||
        candidate->hidden_count != COMPANION_U5_TINYML_HIDDEN_COUNT ||
        candidate->class_count != COMPANION_U5_TINYML_CLASS_COUNT ||
        candidate->hidden_weights == NULL || candidate->hidden_bias == NULL ||
        candidate->output_weights == NULL || candidate->output_bias == NULL ||
        !candidate->trained || !candidate->enabled || !nonempty_string(candidate->model_id) ||
        !nonempty_string(candidate->training_provenance) ||
        !sha256_string_valid(candidate->artifact_sha256) ||
        !sha256_string_valid(candidate->training_data_sha256)) {
        return false;
    }
    if (candidate->development_only) {
        return candidate->training_sample_count > 0U;
    }
    return candidate->training_sample_count >=
               COMPANION_U5_TINYML_PRODUCTION_MIN_TRAINING_SAMPLES &&
           candidate->validation_sample_count >=
               COMPANION_U5_TINYML_PRODUCTION_MIN_VALIDATION_SAMPLES &&
           candidate->validation_accuracy_per_mille >=
               COMPANION_U5_TINYML_PRODUCTION_MIN_ACCURACY_PER_MILLE &&
           candidate->validation_macro_recall_per_mille >=
               COMPANION_U5_TINYML_PRODUCTION_MIN_MACRO_RECALL_PER_MILLE;
}

bool companion_u5_tinyml_model_runtime_eligible(const companion_u5_tinyml_model_info_t *candidate) {
    return companion_u5_tinyml_model_metadata_valid(candidate) && !candidate->development_only;
}
