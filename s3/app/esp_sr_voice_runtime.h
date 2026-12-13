#ifndef COMPANION_S3_ESP_SR_VOICE_RUNTIME_H
#define COMPANION_S3_ESP_SR_VOICE_RUNTIME_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_sr_voice_model_contract.h"

typedef enum {
    COMPANION_S3_ESP_SR_VOICE_RUNTIME_WAIT_WAKE = 0,
    COMPANION_S3_ESP_SR_VOICE_RUNTIME_WAIT_COMMAND,
    COMPANION_S3_ESP_SR_VOICE_RUNTIME_FAULT
} companion_s3_esp_sr_voice_runtime_state_t;

typedef enum {
    COMPANION_S3_ESP_SR_VOICE_RUNTIME_OK = 0,
    COMPANION_S3_ESP_SR_VOICE_RUNTIME_INVALID_INPUT,
    COMPANION_S3_ESP_SR_VOICE_RUNTIME_INVALID_STATE,
    COMPANION_S3_ESP_SR_VOICE_RUNTIME_PCM_READ_REJECTED,
    COMPANION_S3_ESP_SR_VOICE_RUNTIME_MODEL_REJECTED,
    COMPANION_S3_ESP_SR_VOICE_RUNTIME_EVENT_REJECTED,
    COMPANION_S3_ESP_SR_VOICE_RUNTIME_TIME_REJECTED,
    COMPANION_S3_ESP_SR_VOICE_RUNTIME_DELIVERY_REJECTED,
    COMPANION_S3_ESP_SR_VOICE_RUNTIME_EVENT_HANDOFF_REJECTED
} companion_s3_esp_sr_voice_runtime_reason_t;

typedef bool (*companion_s3_esp_sr_voice_pcm_read_fn)(void *context, int16_t *pcm,
                                                      size_t requested_samples,
                                                      size_t *received_samples);
typedef bool (*companion_s3_esp_sr_voice_detect_fn)(void *context, const int16_t *pcm,
                                                    size_t samples,
                                                    companion_s3_esp_sr_voice_event_t *event);
typedef bool (*companion_s3_esp_sr_voice_uart_write_fn)(void *context, const uint8_t *frame,
                                                        size_t frame_length);
typedef bool (*companion_s3_esp_sr_voice_command_event_fn)(
    void *context, const companion_s3_esp_sr_voice_event_t *event, uint32_t request_id,
    uint32_t now_ms, uint32_t audio_duration_ms);

typedef struct {
    void *context;
    companion_s3_esp_sr_voice_pcm_read_fn read_pcm;
    companion_s3_esp_sr_voice_detect_fn detect_wake;
    companion_s3_esp_sr_voice_detect_fn detect_command;
    companion_s3_esp_sr_voice_uart_write_fn write_uart;
    /* Optional local-dialogue handoff. It is called only after ESP-SR has
     * produced a high-confidence command. A false result faults the runtime
     * before any U5 intent frame is emitted. */
    companion_s3_esp_sr_voice_command_event_fn on_command_event;
    size_t pcm_samples;
    uint32_t pcm_sample_rate_hz;
    uint16_t minimum_confidence_milli;
    uint32_t command_timeout_ms;
    uint32_t intent_deadline_ms;
} companion_s3_esp_sr_voice_runtime_config_t;

typedef struct {
    companion_s3_esp_sr_voice_runtime_config_t config;
    companion_s3_esp_sr_voice_runtime_state_t state;
    companion_s3_esp_sr_voice_runtime_reason_t last_reason;
    uint32_t wake_started_at_ms;
    uint32_t next_sequence;
    uint32_t next_request_id;
    int16_t pcm[COMPANION_S3_ESP_SR_VOICE_MAX_PCM_SAMPLES];
    bool initialized;
} companion_s3_esp_sr_voice_runtime_t;

/* Executes one fixed-size PCM inference slice. The caller supplies only
 * reviewed board adapters; this module opens no driver and only sends a
 * fixed U5 intent frame after ESP-SR has returned a wake-gated, high-
 * confidence command event. It never controls a physical actuator. */
bool companion_s3_esp_sr_voice_runtime_init(
    companion_s3_esp_sr_voice_runtime_t *runtime,
    const companion_s3_esp_sr_voice_runtime_config_t *config);

bool companion_s3_esp_sr_voice_runtime_step(companion_s3_esp_sr_voice_runtime_t *runtime,
                                            uint32_t now_ms);

/* Clears a transient stream boundary after the owning online session closes.
 * This does not reinitialize models or weaken model/PCM failure handling. */
bool companion_s3_esp_sr_voice_runtime_reset(companion_s3_esp_sr_voice_runtime_t *runtime);

#endif
