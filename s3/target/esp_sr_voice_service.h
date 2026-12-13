#ifndef COMPANION_S3_ESP_SR_VOICE_SERVICE_H
#define COMPANION_S3_ESP_SR_VOICE_SERVICE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_sr_voice_model_backend.h"
#include "esp_sr_voice_runtime.h"

typedef enum {
    COMPANION_S3_ESP_SR_VOICE_SERVICE_UNAVAILABLE = 0,
    COMPANION_S3_ESP_SR_VOICE_SERVICE_READY,
    COMPANION_S3_ESP_SR_VOICE_SERVICE_FAULT
} companion_s3_esp_sr_voice_service_state_t;

typedef struct {
    companion_s3_esp_sr_voice_service_state_t state;
    companion_s3_esp_sr_voice_model_backend_t *model_backend;
    companion_s3_esp_sr_voice_runtime_t *runtime;
} companion_s3_esp_sr_voice_service_t;

/* A NULL model/runtime pair establishes a deliberate unavailable state. A
 * ready service still owns no audio driver; its runtime receives PCM and
 * model callbacks only from a separately reviewed target audio boundary. */
bool companion_s3_esp_sr_voice_service_init(
    companion_s3_esp_sr_voice_service_t *service,
    companion_s3_esp_sr_voice_model_backend_t *model_backend,
    companion_s3_esp_sr_voice_runtime_t *runtime);

bool companion_s3_esp_sr_voice_service_step(companion_s3_esp_sr_voice_service_t *service,
                                            uint32_t now_ms);

#endif
