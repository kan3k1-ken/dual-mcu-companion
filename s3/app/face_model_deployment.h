#ifndef COMPANION_S3_FACE_MODEL_DEPLOYMENT_H
#define COMPANION_S3_FACE_MODEL_DEPLOYMENT_H

#include "storage_target_adapter.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    COMPANION_S3_FACE_MODEL_INVALID = 0,
    COMPANION_S3_FACE_MODEL_DETECTOR,
    COMPANION_S3_FACE_MODEL_FEATURE,
    COMPANION_S3_FACE_MODEL_LANDMARK_MSR,
    COMPANION_S3_FACE_MODEL_LANDMARK_MNP,
} companion_s3_face_model_id_t;

typedef enum {
    COMPANION_S3_FACE_MODEL_DEPLOYMENT_OK = 0,
    COMPANION_S3_FACE_MODEL_DEPLOYMENT_INVALID_MODEL,
    COMPANION_S3_FACE_MODEL_DEPLOYMENT_LENGTH_REJECTED,
    COMPANION_S3_FACE_MODEL_DEPLOYMENT_BUSY,
    COMPANION_S3_FACE_MODEL_DEPLOYMENT_STORAGE_REJECTED,
} companion_s3_face_model_deployment_result_t;

typedef struct {
    const char *path;
    uint32_t byte_count;
    uint8_t sha256[COMPANION_S3_STORAGE_SHA256_BYTES];
} companion_s3_face_model_descriptor_t;

typedef struct companion_s3_face_model_deployment {
    companion_s3_storage_target_adapter_t *storage_adapter;
    companion_s3_face_model_id_t active_model;
    bool active;
} companion_s3_face_model_deployment_t;

bool companion_s3_face_model_deployment_descriptor(
    companion_s3_face_model_id_t model, companion_s3_face_model_descriptor_t *descriptor);

void companion_s3_face_model_deployment_init(
    companion_s3_face_model_deployment_t *deployment,
    companion_s3_storage_target_adapter_t *storage_adapter);

companion_s3_face_model_deployment_result_t
companion_s3_face_model_deployment_begin(companion_s3_face_model_deployment_t *deployment,
                                         companion_s3_face_model_id_t model,
                                         uint32_t content_length);

companion_s3_face_model_deployment_result_t
companion_s3_face_model_deployment_write(companion_s3_face_model_deployment_t *deployment,
                                         const uint8_t *data, size_t length);

companion_s3_face_model_deployment_result_t
companion_s3_face_model_deployment_commit(companion_s3_face_model_deployment_t *deployment);

void companion_s3_face_model_deployment_abort(companion_s3_face_model_deployment_t *deployment);

#endif
