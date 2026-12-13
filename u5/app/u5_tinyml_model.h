#ifndef COMPANION_U5_TINYML_MODEL_H
#define COMPANION_U5_TINYML_MODEL_H

#include <stdint.h>
#include <stdbool.h>

#define COMPANION_U5_TINYML_MODEL_MAGIC (0x5535544DU)
#define COMPANION_U5_TINYML_INPUT_COUNT (8U)
#define COMPANION_U5_TINYML_HIDDEN_COUNT (8U)
#define COMPANION_U5_TINYML_CLASS_COUNT (4U)
#define COMPANION_U5_TINYML_PRODUCTION_MIN_TRAINING_SAMPLES (80U)
#define COMPANION_U5_TINYML_PRODUCTION_MIN_VALIDATION_SAMPLES (16U)
#define COMPANION_U5_TINYML_PRODUCTION_MIN_ACCURACY_PER_MILLE (700U)
#define COMPANION_U5_TINYML_PRODUCTION_MIN_MACRO_RECALL_PER_MILLE (600U)

typedef struct {
    uint32_t magic;
    uint16_t revision;
    uint8_t input_count;
    uint8_t hidden_count;
    uint8_t class_count;
    const int8_t (*hidden_weights)[COMPANION_U5_TINYML_INPUT_COUNT];
    const int32_t *hidden_bias;
    const int8_t (*output_weights)[COMPANION_U5_TINYML_HIDDEN_COUNT];
    const int32_t *output_bias;
    bool trained;
    bool enabled;
    bool development_only;
    uint16_t training_sample_count;
    uint16_t validation_sample_count;
    uint16_t validation_accuracy_per_mille;
    uint16_t validation_macro_recall_per_mille;
    const char *model_id;
    const char *artifact_sha256;
    const char *training_provenance;
    const char *training_data_sha256;
} companion_u5_tinyml_model_info_t;

const companion_u5_tinyml_model_info_t *companion_u5_tinyml_model_info(void);

/* Validates immutable model metadata before a model is allowed to infer. A
 * development fixture may omit production metrics; a production model may not. */
bool companion_u5_tinyml_model_metadata_valid(const companion_u5_tinyml_model_info_t *model);

/* A development-only model may exercise the inference ABI in isolated tests,
 * but may not affect the deployed U5 target runtime. */
bool companion_u5_tinyml_model_runtime_eligible(const companion_u5_tinyml_model_info_t *model);

#endif
