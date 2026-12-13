#include "face_model_deployment.h"

#include <string.h>

static const companion_s3_face_model_descriptor_t k_detector = {
    .path = "/models/s3/espdet_pico_224_224_face.espdl",
    .byte_count = 480384U,
    .sha256 = {0xc9U, 0xa9U, 0x91U, 0xe0U, 0x0aU, 0xecU, 0xa4U, 0x00U, 0x9eU, 0xb2U, 0x77U,
               0x1eU, 0x3fU, 0xccU, 0xf7U, 0xa7U, 0xffU, 0x8aU, 0x47U, 0x78U, 0x1aU, 0x90U,
               0xdcU, 0x66U, 0x70U, 0x16U, 0x92U, 0xfcU, 0xdfU, 0x1fU, 0x1bU, 0x5eU},
};

static const companion_s3_face_model_descriptor_t k_feature = {
    .path = "/models/s3/human_face_feat_mfn_s8_v1.espdl",
    .byte_count = 1295168U,
    .sha256 = {0x6dU, 0xbaU, 0xb0U, 0x4eU, 0xe9U, 0x91U, 0x24U, 0xe2U, 0x6eU, 0xe9U, 0x31U,
               0xc8U, 0x98U, 0x05U, 0x95U, 0x82U, 0x9dU, 0x91U, 0x33U, 0xb0U, 0x43U, 0x69U,
               0x5fU, 0xbfU, 0x6cU, 0xe6U, 0xcaU, 0x59U, 0x3cU, 0x77U, 0x2eU, 0x95U},
};

static const companion_s3_face_model_descriptor_t k_msr = {
    .path = "/models/s3/human_face_detect_msr_s8_v1.espdl",
    .byte_count = 61168U,
    .sha256 = {0xabU, 0x70U, 0x5dU, 0x4bU, 0x83U, 0x1eU, 0xeaU, 0xe9U, 0xffU, 0x21U, 0xfaU,
               0xbfU, 0xe4U, 0x47U, 0x1aU, 0xffU, 0xaeU, 0x10U, 0x06U, 0xa4U, 0xa2U, 0xc2U,
               0x73U, 0xdeU, 0x02U, 0x2bU, 0xacU, 0x26U, 0xdbU, 0x4dU, 0xf9U, 0x73U},
};

static const companion_s3_face_model_descriptor_t k_mnp = {
    .path = "/models/s3/human_face_detect_mnp_s8_v1.espdl",
    .byte_count = 129968U,
    .sha256 = {0xe9U, 0x81U, 0xfeU, 0x21U, 0x07U, 0x28U, 0x1fU, 0x25U, 0xe8U, 0xc5U, 0x4fU,
               0x5fU, 0x09U, 0x1cU, 0x10U, 0x37U, 0xc8U, 0x34U, 0x3aU, 0x9eU, 0x23U, 0xf4U,
               0xc5U, 0x1fU, 0xccU, 0x22U, 0xbdU, 0x37U, 0x72U, 0x8cU, 0x01U, 0x57U},
};

static const companion_s3_face_model_descriptor_t *
descriptor_for(companion_s3_face_model_id_t model) {
    switch (model) {
    case COMPANION_S3_FACE_MODEL_DETECTOR:
        return &k_detector;
    case COMPANION_S3_FACE_MODEL_FEATURE:
        return &k_feature;
    case COMPANION_S3_FACE_MODEL_LANDMARK_MSR:
        return &k_msr;
    case COMPANION_S3_FACE_MODEL_LANDMARK_MNP:
        return &k_mnp;
    case COMPANION_S3_FACE_MODEL_INVALID:
    default:
        return NULL;
    }
}

bool companion_s3_face_model_deployment_descriptor(
    companion_s3_face_model_id_t model, companion_s3_face_model_descriptor_t *descriptor) {
    const companion_s3_face_model_descriptor_t *const source = descriptor_for(model);

    if (source == NULL || descriptor == NULL) {
        return false;
    }
    *descriptor = *source;
    return true;
}

void companion_s3_face_model_deployment_init(
    companion_s3_face_model_deployment_t *deployment,
    companion_s3_storage_target_adapter_t *storage_adapter) {
    if (deployment == NULL) {
        return;
    }
    (void)memset(deployment, 0, sizeof(*deployment));
    deployment->storage_adapter = storage_adapter;
}

void companion_s3_face_model_deployment_abort(companion_s3_face_model_deployment_t *deployment) {
    if (deployment == NULL) {
        return;
    }
    if (deployment->active && deployment->storage_adapter != NULL) {
        (void)companion_s3_storage_target_adapter_abort(deployment->storage_adapter);
    }
    deployment->active = false;
    deployment->active_model = COMPANION_S3_FACE_MODEL_INVALID;
}

companion_s3_face_model_deployment_result_t
companion_s3_face_model_deployment_begin(companion_s3_face_model_deployment_t *deployment,
                                         companion_s3_face_model_id_t model,
                                         uint32_t content_length) {
    const companion_s3_face_model_descriptor_t *descriptor;
    companion_s3_storage_write_manifest_t manifest = {0};
    companion_s3_storage_result_t result;

    if (deployment == NULL || deployment->storage_adapter == NULL) {
        return COMPANION_S3_FACE_MODEL_DEPLOYMENT_STORAGE_REJECTED;
    }
    descriptor = descriptor_for(model);
    if (descriptor == NULL) {
        return COMPANION_S3_FACE_MODEL_DEPLOYMENT_INVALID_MODEL;
    }
    if (content_length != descriptor->byte_count) {
        return COMPANION_S3_FACE_MODEL_DEPLOYMENT_LENGTH_REJECTED;
    }
    if (deployment->active) {
        return COMPANION_S3_FACE_MODEL_DEPLOYMENT_BUSY;
    }

    manifest.byte_count = descriptor->byte_count;
    (void)memcpy(manifest.sha256, descriptor->sha256, sizeof(manifest.sha256));
    result = companion_s3_storage_target_adapter_begin(
        deployment->storage_adapter, descriptor->path, strlen(descriptor->path) + 1U, &manifest);
    if (!result.accepted) {
        /* A backend begin failure has ambiguous physical state. Attempt its
         * bounded cleanup before the storage policy requires recovery. */
        (void)companion_s3_storage_target_adapter_abort(deployment->storage_adapter);
        return COMPANION_S3_FACE_MODEL_DEPLOYMENT_STORAGE_REJECTED;
    }
    deployment->active_model = model;
    deployment->active = true;
    return COMPANION_S3_FACE_MODEL_DEPLOYMENT_OK;
}

companion_s3_face_model_deployment_result_t
companion_s3_face_model_deployment_write(companion_s3_face_model_deployment_t *deployment,
                                         const uint8_t *data, size_t length) {
    companion_s3_storage_result_t result;

    if (deployment == NULL || !deployment->active || deployment->storage_adapter == NULL ||
        data == NULL || length == 0U) {
        return COMPANION_S3_FACE_MODEL_DEPLOYMENT_STORAGE_REJECTED;
    }
    result = companion_s3_storage_target_adapter_write(deployment->storage_adapter, data, length);
    if (!result.accepted) {
        companion_s3_face_model_deployment_abort(deployment);
        return COMPANION_S3_FACE_MODEL_DEPLOYMENT_STORAGE_REJECTED;
    }
    return COMPANION_S3_FACE_MODEL_DEPLOYMENT_OK;
}

companion_s3_face_model_deployment_result_t
companion_s3_face_model_deployment_commit(companion_s3_face_model_deployment_t *deployment) {
    companion_s3_storage_result_t result;

    if (deployment == NULL || !deployment->active || deployment->storage_adapter == NULL) {
        return COMPANION_S3_FACE_MODEL_DEPLOYMENT_STORAGE_REJECTED;
    }
    result = companion_s3_storage_target_adapter_commit(deployment->storage_adapter);
    deployment->active = false;
    deployment->active_model = COMPANION_S3_FACE_MODEL_INVALID;
    if (!result.accepted) {
        (void)companion_s3_storage_target_adapter_abort(deployment->storage_adapter);
        return COMPANION_S3_FACE_MODEL_DEPLOYMENT_STORAGE_REJECTED;
    }
    return COMPANION_S3_FACE_MODEL_DEPLOYMENT_OK;
}
