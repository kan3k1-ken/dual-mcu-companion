#ifndef COMPANION_S3_ESP_SR_VOICE_MODEL_BACKEND_H
#define COMPANION_S3_ESP_SR_VOICE_MODEL_BACKEND_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_sr_voice_model_contract.h"
#include "xiaozhi_wake_audio_cache.h"

typedef enum {
    COMPANION_S3_ESP_SR_VOICE_MODEL_UNAVAILABLE = 0,
    COMPANION_S3_ESP_SR_VOICE_MODEL_READY,
    COMPANION_S3_ESP_SR_VOICE_MODEL_FAULT
} companion_s3_esp_sr_voice_model_state_t;

typedef struct {
    const char *model_partition_label;
    const char *language;
    const companion_s3_esp_sr_command_binding_t *bindings;
    const char *const *command_phrases;
    size_t command_count;
    uint16_t minimum_confidence_milli;
    uint32_t command_window_ms;
    float command_detection_threshold;
} companion_s3_esp_sr_voice_model_config_t;

typedef struct {
    companion_s3_esp_sr_voice_model_state_t state;
    companion_s3_esp_sr_voice_model_config_t config;
    companion_s3_esp_sr_voice_model_contract_t contract;
    void *models;
    void *wakenet_interface;
    void *wakenet_data;
    void *multinet_interface;
    void *multinet_data;
    void *afe_interface;
    void *afe_data;
    uint32_t sample_rate_hz;
    size_t wakenet_chunk_samples;
    size_t multinet_chunk_samples;
    int16_t wakenet_pcm[COMPANION_S3_ESP_SR_VOICE_MAX_PCM_SAMPLES];
    size_t wakenet_pcm_samples;
    int16_t multinet_pcm[COMPANION_S3_ESP_SR_VOICE_MAX_PCM_SAMPLES];
    size_t multinet_pcm_samples;
    int16_t afe_pcm[COMPANION_S3_ESP_SR_VOICE_MAX_PCM_SAMPLES];
    size_t afe_pcm_samples;
    int afe_wakeup_state;
    int afe_last_logged_wakeup_state;
    bool afe_wakeup_enabled;
    int16_t afe_feed_pcm[COMPANION_S3_ESP_SR_VOICE_MAX_PCM_SAMPLES * 2U];
    size_t afe_feed_pcm_samples;
    int16_t *wake_audio_cache_storage;
    companion_s3_xiaozhi_wake_audio_cache_t wake_audio_cache;
    bool wake_audio_cache_ready;
    bool wake_audio_capture_enabled;
} companion_s3_esp_sr_voice_model_backend_t;

/* Initializes actual ESP-SR neural models. It does not open an audio device,
 * issue actuator commands, or grant authorization. PCM feeding remains owned
 * by the board-specific audio task. */
bool companion_s3_esp_sr_voice_model_backend_init(
    companion_s3_esp_sr_voice_model_backend_t *backend,
    const companion_s3_esp_sr_voice_model_config_t *config);

void companion_s3_esp_sr_voice_model_backend_deinit(
    companion_s3_esp_sr_voice_model_backend_t *backend);

bool companion_s3_esp_sr_voice_model_backend_detect_wake(
    companion_s3_esp_sr_voice_model_backend_t *backend, const int16_t *pcm, size_t samples,
    companion_s3_esp_sr_voice_event_t *event);

bool companion_s3_esp_sr_voice_model_backend_detect_command(
    companion_s3_esp_sr_voice_model_backend_t *backend, const int16_t *pcm, size_t samples,
    companion_s3_esp_sr_voice_event_t *event);

/* Drops buffered AFE/MultiNet stream data at a transport session boundary. */
bool companion_s3_esp_sr_voice_model_backend_reset_stream(
    companion_s3_esp_sr_voice_model_backend_t *backend);

/* Returns the official wake-word cache owned by the AFE backend. The pointer
 * remains valid until backend deinitialization and is used only by the S3
 * network owner after a WakeNet event. */
companion_s3_xiaozhi_wake_audio_cache_t *companion_s3_esp_sr_voice_model_backend_wake_audio_cache(
    companion_s3_esp_sr_voice_model_backend_t *backend);

#endif
