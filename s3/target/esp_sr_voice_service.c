#include "esp_sr_voice_service.h"

#include <stddef.h>

static bool audio_shapes_compatible(const companion_s3_esp_sr_voice_model_backend_t *model_backend,
                                    const companion_s3_esp_sr_voice_runtime_t *runtime) {
    return model_backend->sample_rate_hz == 16000U && model_backend->wakenet_chunk_samples > 0U &&
           model_backend->multinet_chunk_samples > 0U &&
           model_backend->wakenet_chunk_samples <= COMPANION_S3_ESP_SR_VOICE_MAX_PCM_SAMPLES &&
           model_backend->multinet_chunk_samples <= COMPANION_S3_ESP_SR_VOICE_MAX_PCM_SAMPLES &&
           runtime->config.pcm_samples > 0U &&
           runtime->config.pcm_samples <= COMPANION_S3_ESP_SR_VOICE_MAX_PCM_SAMPLES &&
           runtime->config.pcm_sample_rate_hz == model_backend->sample_rate_hz;
}

bool companion_s3_esp_sr_voice_service_init(
    companion_s3_esp_sr_voice_service_t *service,
    companion_s3_esp_sr_voice_model_backend_t *model_backend,
    companion_s3_esp_sr_voice_runtime_t *runtime) {
    if (service == NULL) {
        return false;
    }
    *service = (companion_s3_esp_sr_voice_service_t){
        .state = COMPANION_S3_ESP_SR_VOICE_SERVICE_UNAVAILABLE,
    };
    if (model_backend == NULL && runtime == NULL) {
        return true;
    }
    if (model_backend == NULL || runtime == NULL || !runtime->initialized ||
        model_backend->state != COMPANION_S3_ESP_SR_VOICE_MODEL_READY ||
        !audio_shapes_compatible(model_backend, runtime)) {
        service->state = COMPANION_S3_ESP_SR_VOICE_SERVICE_FAULT;
        return false;
    }
    service->model_backend = model_backend;
    service->runtime = runtime;
    service->state = COMPANION_S3_ESP_SR_VOICE_SERVICE_READY;
    return true;
}

bool companion_s3_esp_sr_voice_service_step(companion_s3_esp_sr_voice_service_t *service,
                                            uint32_t now_ms) {
    if (service == NULL || service->state != COMPANION_S3_ESP_SR_VOICE_SERVICE_READY ||
        service->model_backend == NULL || service->runtime == NULL) {
        return false;
    }
    if (!companion_s3_esp_sr_voice_runtime_step(service->runtime, now_ms)) {
        service->state = COMPANION_S3_ESP_SR_VOICE_SERVICE_FAULT;
        return false;
    }
    return true;
}
