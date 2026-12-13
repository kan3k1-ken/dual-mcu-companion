#include "esp_sr_voice_runtime.h"

#include <stddef.h>
#include <string.h>

#include "intent_gateway.h"

static bool valid_intent(companion_intent_t intent) {
    return intent >= COMPANION_INTENT_STOP && intent < COMPANION_INTENT_COUNT;
}

static bool valid_config(const companion_s3_esp_sr_voice_runtime_config_t *config) {
    return config != NULL && config->read_pcm != NULL && config->detect_wake != NULL &&
           config->detect_command != NULL && config->write_uart != NULL &&
           config->pcm_samples > 0U &&
           config->pcm_samples <= COMPANION_S3_ESP_SR_VOICE_MAX_PCM_SAMPLES &&
           config->pcm_sample_rate_hz > 0U && config->minimum_confidence_milli <= 1000U &&
           config->command_timeout_ms > 0U &&
           config->command_timeout_ms < COMPANION_MAX_MONOTONIC_INTERVAL_MS &&
           config->intent_deadline_ms > 0U &&
           config->intent_deadline_ms < COMPANION_MAX_MONOTONIC_INTERVAL_MS;
}

static uint32_t next_nonzero(uint32_t *counter) {
    ++(*counter);
    if (*counter == 0U) {
        ++(*counter);
    }
    return *counter;
}

static void fault(companion_s3_esp_sr_voice_runtime_t *runtime,
                  companion_s3_esp_sr_voice_runtime_reason_t reason) {
    runtime->state = COMPANION_S3_ESP_SR_VOICE_RUNTIME_FAULT;
    runtime->last_reason = reason;
}

static bool event_is_valid_command(const companion_s3_esp_sr_voice_runtime_t *runtime,
                                   const companion_s3_esp_sr_voice_event_t *event) {
    return event->kind == COMPANION_S3_ESP_SR_VOICE_EVENT_COMMAND && valid_intent(event->intent) &&
           event->confidence_milli >= runtime->config.minimum_confidence_milli &&
           event->confidence_milli <= 1000U;
}

static bool emit_intent(companion_s3_esp_sr_voice_runtime_t *runtime, companion_intent_t intent,
                        uint32_t now_ms, uint32_t sequence, uint32_t request_id) {
    uint8_t frame[COMPANION_UART_INTENT_FRAME_SIZE];
    const uint32_t deadline_ms = now_ms + runtime->config.intent_deadline_ms;

    if (companion_s3_intent_gateway_encode(intent, sequence, deadline_ms, request_id, frame,
                                           sizeof(frame)) != sizeof(frame) ||
        !runtime->config.write_uart(runtime->config.context, frame, sizeof(frame))) {
        fault(runtime, COMPANION_S3_ESP_SR_VOICE_RUNTIME_DELIVERY_REJECTED);
        return false;
    }
    runtime->state = COMPANION_S3_ESP_SR_VOICE_RUNTIME_WAIT_WAKE;
    runtime->last_reason = COMPANION_S3_ESP_SR_VOICE_RUNTIME_OK;
    return true;
}

bool companion_s3_esp_sr_voice_runtime_init(
    companion_s3_esp_sr_voice_runtime_t *runtime,
    const companion_s3_esp_sr_voice_runtime_config_t *config) {
    if (runtime == NULL || !valid_config(config)) {
        return false;
    }
    (void)memset(runtime, 0, sizeof(*runtime));
    runtime->config = *config;
    runtime->state = COMPANION_S3_ESP_SR_VOICE_RUNTIME_WAIT_WAKE;
    runtime->last_reason = COMPANION_S3_ESP_SR_VOICE_RUNTIME_OK;
    runtime->initialized = true;
    return true;
}

bool companion_s3_esp_sr_voice_runtime_step(companion_s3_esp_sr_voice_runtime_t *runtime,
                                            uint32_t now_ms) {
    companion_s3_esp_sr_voice_event_t event = {
        .kind = COMPANION_S3_ESP_SR_VOICE_EVENT_NONE,
        .intent = COMPANION_INTENT_COUNT,
        .confidence_milli = 0U,
    };
    companion_s3_esp_sr_voice_detect_fn detect;
    size_t received_samples = 0U;
    uint32_t sequence;
    uint32_t request_id;

    if (runtime == NULL || !runtime->initialized ||
        runtime->state == COMPANION_S3_ESP_SR_VOICE_RUNTIME_FAULT) {
        if (runtime != NULL) {
            runtime->last_reason = COMPANION_S3_ESP_SR_VOICE_RUNTIME_INVALID_STATE;
        }
        return false;
    }
    if (runtime->state == COMPANION_S3_ESP_SR_VOICE_RUNTIME_WAIT_COMMAND) {
        const uint32_t elapsed_ms = now_ms - runtime->wake_started_at_ms;
        if (elapsed_ms >= COMPANION_MAX_MONOTONIC_INTERVAL_MS) {
            fault(runtime, COMPANION_S3_ESP_SR_VOICE_RUNTIME_TIME_REJECTED);
            return false;
        }
        if (elapsed_ms >= runtime->config.command_timeout_ms) {
            runtime->state = COMPANION_S3_ESP_SR_VOICE_RUNTIME_WAIT_WAKE;
            runtime->last_reason = COMPANION_S3_ESP_SR_VOICE_RUNTIME_OK;
            return true;
        }
        detect = runtime->config.detect_command;
    } else {
        detect = runtime->config.detect_wake;
    }
    if (!runtime->config.read_pcm(runtime->config.context, runtime->pcm,
                                  runtime->config.pcm_samples, &received_samples) ||
        received_samples != runtime->config.pcm_samples) {
        fault(runtime, COMPANION_S3_ESP_SR_VOICE_RUNTIME_PCM_READ_REJECTED);
        return false;
    }
    if (!detect(runtime->config.context, runtime->pcm, runtime->config.pcm_samples, &event)) {
        fault(runtime, COMPANION_S3_ESP_SR_VOICE_RUNTIME_MODEL_REJECTED);
        return false;
    }
    if (runtime->state == COMPANION_S3_ESP_SR_VOICE_RUNTIME_WAIT_WAKE) {
        if (event.kind == COMPANION_S3_ESP_SR_VOICE_EVENT_WAKE) {
            runtime->wake_started_at_ms = now_ms;
            runtime->state = COMPANION_S3_ESP_SR_VOICE_RUNTIME_WAIT_COMMAND;
            runtime->last_reason = COMPANION_S3_ESP_SR_VOICE_RUNTIME_OK;
        }
        return true;
    }
    if (event.kind == COMPANION_S3_ESP_SR_VOICE_EVENT_NONE) {
        runtime->last_reason = COMPANION_S3_ESP_SR_VOICE_RUNTIME_OK;
        return true;
    }
    if (!event_is_valid_command(runtime, &event)) {
        runtime->state = COMPANION_S3_ESP_SR_VOICE_RUNTIME_WAIT_WAKE;
        runtime->last_reason = COMPANION_S3_ESP_SR_VOICE_RUNTIME_EVENT_REJECTED;
        return true;
    }
    sequence = next_nonzero(&runtime->next_sequence);
    request_id = next_nonzero(&runtime->next_request_id);
    if (runtime->config.on_command_event != NULL) {
        const uint32_t elapsed_ms = now_ms - runtime->wake_started_at_ms;
        const uint64_t frame_duration_numerator = (uint64_t)runtime->config.pcm_samples * 1000U;
        const uint32_t frame_duration_ms =
            (uint32_t)((frame_duration_numerator + runtime->config.pcm_sample_rate_hz - 1U) /
                       runtime->config.pcm_sample_rate_hz);
        const uint32_t audio_duration_ms = elapsed_ms + frame_duration_ms;

        if (audio_duration_ms >= COMPANION_MAX_MONOTONIC_INTERVAL_MS ||
            !runtime->config.on_command_event(runtime->config.context, &event, request_id, now_ms,
                                              audio_duration_ms)) {
            fault(runtime, COMPANION_S3_ESP_SR_VOICE_RUNTIME_EVENT_HANDOFF_REJECTED);
            return false;
        }
    }
    return emit_intent(runtime, event.intent, now_ms, sequence, request_id);
}

bool companion_s3_esp_sr_voice_runtime_reset(companion_s3_esp_sr_voice_runtime_t *runtime) {
    if (runtime == NULL || !runtime->initialized) {
        return false;
    }
    runtime->state = COMPANION_S3_ESP_SR_VOICE_RUNTIME_WAIT_WAKE;
    runtime->last_reason = COMPANION_S3_ESP_SR_VOICE_RUNTIME_OK;
    runtime->wake_started_at_ms = 0U;
    return true;
}
