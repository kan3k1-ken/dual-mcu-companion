#include "xiaozhi_opus_audio_target.h"

#include "esp_audio_types.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_opus_dec.h"

#include <string.h>

static bool decode(void *context, const uint8_t *opus, size_t opus_bytes, int16_t *pcm,
                   size_t pcm_capacity, size_t *decoded_samples) {
    companion_s3_xiaozhi_opus_audio_target_t *target = context;
    esp_audio_dec_in_raw_t raw;
    esp_audio_dec_out_frame_t output;
    esp_audio_dec_info_t info = {0};

    if (target == NULL || !target->initialized || target->decoder == NULL || opus == NULL ||
        opus_bytes == 0U || pcm == NULL || pcm_capacity == 0U || decoded_samples == NULL) {
        return false;
    }
    raw = (esp_audio_dec_in_raw_t){
        .buffer = (uint8_t *)opus,
        .len = (uint32_t)opus_bytes,
        .consumed = 0U,
        .frame_recover = ESP_AUDIO_DEC_RECOVERY_NONE,
    };
    output = (esp_audio_dec_out_frame_t){
        .buffer = (uint8_t *)pcm,
        .len = (uint32_t)(pcm_capacity * sizeof(*pcm)),
        .decoded_size = 0U,
    };
    const int decode_result = esp_opus_dec_decode(target->decoder, &raw, &output, &info);
    if (decode_result != ESP_AUDIO_ERR_OK || raw.consumed != opus_bytes ||
        output.decoded_size == 0U || output.decoded_size % sizeof(*pcm) != 0U ||
        output.decoded_size > pcm_capacity * sizeof(*pcm)) {
        ESP_LOGW("xiaozhi", "Opus TTS decode rejected err=%d consumed=%u/%u decoded=%u",
                 (int)decode_result, (unsigned)raw.consumed, (unsigned)opus_bytes,
                 (unsigned)output.decoded_size);
        return false;
    }
    *decoded_samples = output.decoded_size / sizeof(*pcm);
    return true;
}

static bool write_pcm(void *context, const int16_t *pcm, size_t samples) {
    companion_s3_xiaozhi_opus_audio_target_t *target = context;

    const bool ok = target != NULL && target->initialized && target->audio != NULL &&
                    companion_s3_i2s_audio_backend_write_pcm(target->audio, pcm, samples);
    if (!ok) {
        ESP_LOGW("xiaozhi", "TTS PCM playback rejected samples=%u initialized=%u audio=%p",
                 (unsigned)samples, target != NULL && target->initialized ? 1U : 0U,
                 target == NULL ? NULL : (void *)target->audio);
    }
    return ok;
}

static void log_drop(const char *kind, uint32_t dropped) {
    if (dropped == 1U || (dropped % 16U) == 0U) {
        ESP_LOGW("xiaozhi", "TTS %s queue full; packet dropped total=%u", kind, (unsigned)dropped);
    }
}

static uint32_t increment_counter(atomic_uint_fast32_t *counter) {
    return (uint32_t)(atomic_fetch_add_explicit(counter, 1U, memory_order_relaxed) + 1U);
}

static void tts_decode_task(void *context) {
    companion_s3_xiaozhi_opus_audio_target_t *target = context;
    companion_s3_xiaozhi_tts_opus_packet_t packet;
    companion_s3_xiaozhi_tts_pcm_frame_t frame;

    if (target == NULL) {
        vTaskSuspend(NULL);
        return;
    }
    while (atomic_load_explicit(&target->tasks_running, memory_order_acquire)) {
        /* Match the official OpusCodecTask: do not consume another network
         * packet while the bounded playback queue has no slot. This preserves
         * packet order and keeps backpressure local to TTS. */
        while (target->playback_queue != NULL &&
               uxQueueSpacesAvailable(target->playback_queue) == 0U &&
               atomic_load_explicit(&target->tasks_running, memory_order_acquire)) {
            vTaskDelay(pdMS_TO_TICKS(1U));
        }
        if (!atomic_load_explicit(&target->tasks_running, memory_order_acquire)) {
            break;
        }
        if (xQueueReceive(target->decode_queue, &packet, portMAX_DELAY) != pdPASS) {
            continue;
        }
        if (packet.count == 0U &&
            !atomic_load_explicit(&target->tasks_running, memory_order_acquire)) {
            break;
        }
        if (packet.count == 0U) {
            continue;
        }
        const uint32_t packet_generation = packet.generation;
        if (packet_generation !=
            (uint32_t)atomic_load_explicit(&target->playback_generation, memory_order_acquire)) {
            continue;
        }
        size_t decoded_samples = 0U;
        bool decoded = false;
        if (xSemaphoreTake(target->decoder_mutex, portMAX_DELAY) == pdTRUE) {
            if (packet_generation == (uint32_t)atomic_load_explicit(&target->playback_generation,
                                                                    memory_order_acquire)) {
                decoded = companion_s3_xiaozhi_opus_audio_bridge_decode(
                    &target->bridge, packet.bytes, packet.count, frame.samples,
                    COMPANION_S3_XIAOZHI_PCM_FRAME_SAMPLES, &decoded_samples);
            }
            (void)xSemaphoreGive(target->decoder_mutex);
        }
        if (!decoded || decoded_samples == 0U ||
            decoded_samples > COMPANION_S3_XIAOZHI_PCM_FRAME_SAMPLES) {
            continue;
        }
        frame.count = (uint16_t)decoded_samples;
        frame.generation = packet_generation;
        if (xSemaphoreTake(target->queue_mutex, portMAX_DELAY) == pdTRUE) {
            const bool current_generation =
                atomic_load_explicit(&target->tasks_running, memory_order_acquire) &&
                packet_generation == (uint32_t)atomic_load_explicit(&target->playback_generation,
                                                                    memory_order_acquire);
            const BaseType_t queued =
                current_generation ? xQueueSend(target->playback_queue, &frame, 0U) : pdFAIL;
            (void)xSemaphoreGive(target->queue_mutex);
            if (queued != pdPASS) {
                if (current_generation) {
                    const uint32_t dropped = increment_counter(&target->playback_dropped_packets);
                    log_drop("playback", dropped);
                }
            }
        }
    }
    /* WithCaps tasks are deleted by their owner after this completion boundary. */
    vTaskSuspend(NULL);
}

static void tts_output_task(void *context) {
    companion_s3_xiaozhi_opus_audio_target_t *target = context;
    companion_s3_xiaozhi_tts_pcm_frame_t frame;

    if (target == NULL) {
        vTaskSuspend(NULL);
        return;
    }
    while (atomic_load_explicit(&target->tasks_running, memory_order_acquire)) {
        if (xQueueReceive(target->playback_queue, &frame, portMAX_DELAY) != pdPASS) {
            continue;
        }
        if (frame.count == 0U &&
            !atomic_load_explicit(&target->tasks_running, memory_order_acquire)) {
            break;
        }
        if (frame.count == 0U || target->playback_mutex == NULL ||
            xSemaphoreTake(target->playback_mutex, portMAX_DELAY) != pdTRUE) {
            continue;
        }
        const bool current_generation =
            atomic_load_explicit(&target->tasks_running, memory_order_acquire) &&
            frame.generation ==
                (uint32_t)atomic_load_explicit(&target->playback_generation, memory_order_acquire);
        if (current_generation) {
            /* Only this task may call the potentially blocking I2S writer. */
            (void)companion_s3_xiaozhi_opus_audio_bridge_write_pcm(&target->bridge, frame.samples,
                                                                   frame.count);
        }
        (void)xSemaphoreGive(target->playback_mutex);
    }
    vTaskSuspend(NULL);
}

bool companion_s3_xiaozhi_opus_audio_target_init(companion_s3_xiaozhi_opus_audio_target_t *target,
                                                 companion_s3_i2s_audio_backend_t *audio) {
    esp_opus_dec_cfg_t decoder_config = {
        .sample_rate = 16000U,
        .channel = ESP_AUDIO_MONO,
        .frame_duration = ESP_OPUS_DEC_FRAME_DURATION_60_MS,
        .self_delimited = false,
    };
    const companion_s3_xiaozhi_opus_audio_bridge_config_t bridge_config = {
        .context = target,
        .decode = decode,
        .write_pcm = write_pcm,
    };

    if (target == NULL || audio == NULL) {
        return false;
    }
    (void)memset(target, 0, sizeof(*target));
    atomic_init(&target->tasks_running, false);
    atomic_init(&target->playback_generation, 1U);
    atomic_init(&target->received_packets, 0U);
    atomic_init(&target->decode_dropped_packets, 0U);
    atomic_init(&target->playback_dropped_packets, 0U);
    target->audio = audio;
    target->decode_queue = xQueueCreateWithCaps(COMPANION_S3_XIAOZHI_TTS_DECODE_QUEUE_CAPACITY,
                                                sizeof(companion_s3_xiaozhi_tts_opus_packet_t),
                                                MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    target->playback_queue = xQueueCreateWithCaps(COMPANION_S3_XIAOZHI_TTS_PLAYBACK_QUEUE_CAPACITY,
                                                  sizeof(companion_s3_xiaozhi_tts_pcm_frame_t),
                                                  MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    target->queue_mutex = xSemaphoreCreateMutex();
    target->decoder_mutex = xSemaphoreCreateMutex();
    target->playback_mutex = xSemaphoreCreateMutex();
    if (target->decode_queue == NULL || target->playback_queue == NULL ||
        target->queue_mutex == NULL || target->decoder_mutex == NULL ||
        target->playback_mutex == NULL ||
        esp_opus_dec_open(&decoder_config, sizeof(decoder_config), &target->decoder) !=
            ESP_AUDIO_ERR_OK ||
        target->decoder == NULL) {
        companion_s3_xiaozhi_opus_audio_target_deinit(target);
        return false;
    }
    target->initialized = true;
    if (!companion_s3_xiaozhi_opus_audio_bridge_init(&target->bridge, &bridge_config)) {
        companion_s3_xiaozhi_opus_audio_target_deinit(target);
        return false;
    }
    atomic_store_explicit(&target->tasks_running, true, memory_order_release);
    if (xTaskCreateWithCaps(tts_decode_task, "xiaozhi_tts_decode",
                            COMPANION_S3_XIAOZHI_TTS_DECODE_TASK_STACK_BYTES, target, 2U,
                            &target->decode_task, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS ||
        xTaskCreateWithCaps(tts_output_task, "xiaozhi_tts_output",
                            COMPANION_S3_XIAOZHI_TTS_OUTPUT_TASK_STACK_BYTES, target, 4U,
                            &target->output_task, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS) {
        companion_s3_xiaozhi_opus_audio_target_deinit(target);
        return false;
    }
    return true;
}

bool companion_s3_xiaozhi_opus_audio_target_on_audio(void *context, const uint8_t *opus,
                                                     size_t opus_bytes) {
    companion_s3_xiaozhi_opus_audio_target_t *target = context;
    companion_s3_xiaozhi_tts_opus_packet_t packet;

    if (target == NULL || !target->initialized ||
        !atomic_load_explicit(&target->tasks_running, memory_order_acquire) || opus == NULL ||
        opus_bytes == 0U || opus_bytes > COMPANION_S3_XIAOZHI_OPUS_PACKET_MAX_BYTES ||
        target->decode_queue == NULL) {
        return false;
    }
    packet.count = (uint16_t)opus_bytes;
    if (target->queue_mutex == NULL || xSemaphoreTake(target->queue_mutex, 0U) != pdTRUE) {
        const uint32_t dropped = increment_counter(&target->decode_dropped_packets);
        log_drop("decode", dropped);
        return true;
    }
    if (!atomic_load_explicit(&target->tasks_running, memory_order_acquire)) {
        (void)xSemaphoreGive(target->queue_mutex);
        const uint32_t dropped = increment_counter(&target->decode_dropped_packets);
        log_drop("decode", dropped);
        return true;
    }
    packet.generation =
        (uint32_t)atomic_load_explicit(&target->playback_generation, memory_order_acquire);
    (void)memcpy(packet.bytes, opus, opus_bytes);
    const BaseType_t queued = xQueueSend(target->decode_queue, &packet, 0U);
    (void)xSemaphoreGive(target->queue_mutex);
    if (queued != pdPASS) {
        const uint32_t dropped = increment_counter(&target->decode_dropped_packets);
        log_drop("decode", dropped);
        /* Backpressure is local to TTS; never revoke a valid WebSocket turn. */
        return true;
    }
    (void)increment_counter(&target->received_packets);
    return true;
}

void companion_s3_xiaozhi_opus_audio_target_reset(void *context) {
    companion_s3_xiaozhi_opus_audio_target_t *target = context;
    companion_s3_xiaozhi_tts_opus_packet_t stale_packet;
    companion_s3_xiaozhi_tts_pcm_frame_t stale_frame;

    if (target == NULL || !target->initialized) {
        return;
    }

    /* Invalidate already-admitted frames before waiting on either worker. */
    (void)atomic_fetch_add_explicit(&target->playback_generation, 1U, memory_order_acq_rel);
    if (target->decoder_mutex == NULL ||
        xSemaphoreTake(target->decoder_mutex, portMAX_DELAY) == pdTRUE) {
        if (target->decoder != NULL) {
            (void)esp_opus_dec_reset(target->decoder);
        }
        /* The decode worker takes decoder_mutex before queue_mutex. Keep the
         * same order here so a session boundary cannot deadlock with decode. */
        if (target->queue_mutex != NULL &&
            xSemaphoreTake(target->queue_mutex, portMAX_DELAY) == pdTRUE) {
            if (target->decode_queue != NULL) {
                /* Drain under the queue mutex instead of resetting a queue
                 * that may still have a worker blocked on it. */
                while (xQueueReceive(target->decode_queue, &stale_packet, 0U) == pdPASS) {
                }
            }
            if (target->playback_queue != NULL) {
                while (xQueueReceive(target->playback_queue, &stale_frame, 0U) == pdPASS) {
                }
            }
            (void)xSemaphoreGive(target->queue_mutex);
        }
        if (target->decoder_mutex != NULL) {
            (void)xSemaphoreGive(target->decoder_mutex);
        }
    }
    if (target->playback_mutex != NULL &&
        xSemaphoreTake(target->playback_mutex, portMAX_DELAY) == pdTRUE) {
        /* Wait for an in-flight I2S write to finish before the next turn. */
        (void)xSemaphoreGive(target->playback_mutex);
    }
}

void companion_s3_xiaozhi_opus_audio_target_deinit(
    companion_s3_xiaozhi_opus_audio_target_t *target) {
    companion_s3_xiaozhi_tts_opus_packet_t stop_packet = {0};
    companion_s3_xiaozhi_tts_pcm_frame_t stop_frame = {0};

    if (target == NULL) {
        return;
    }
    atomic_store_explicit(&target->tasks_running, false, memory_order_release);
    if (target->queue_mutex != NULL &&
        xSemaphoreTake(target->queue_mutex, portMAX_DELAY) == pdTRUE) {
        if (target->decode_queue != NULL) {
            (void)xQueueReset(target->decode_queue);
            (void)xQueueSend(target->decode_queue, &stop_packet, 0U);
        }
        if (target->playback_queue != NULL) {
            (void)xQueueReset(target->playback_queue);
            (void)xQueueSend(target->playback_queue, &stop_frame, 0U);
        }
        (void)xSemaphoreGive(target->queue_mutex);
    }
    if (target->playback_mutex != NULL &&
        xSemaphoreTake(target->playback_mutex, portMAX_DELAY) == pdTRUE) {
        (void)xSemaphoreGive(target->playback_mutex);
    }
    if (target->queue_mutex != NULL &&
        xSemaphoreTake(target->queue_mutex, portMAX_DELAY) == pdTRUE) {
        (void)xSemaphoreGive(target->queue_mutex);
    }
    if (target->decoder_mutex != NULL &&
        xSemaphoreTake(target->decoder_mutex, portMAX_DELAY) == pdTRUE) {
        (void)xSemaphoreGive(target->decoder_mutex);
    }
    if (target->decode_task != NULL) {
        vTaskDeleteWithCaps(target->decode_task);
        target->decode_task = NULL;
    }
    if (target->output_task != NULL) {
        vTaskDeleteWithCaps(target->output_task);
        target->output_task = NULL;
    }
    if (target->decoder_mutex != NULL) {
        vSemaphoreDelete(target->decoder_mutex);
        target->decoder_mutex = NULL;
    }
    if (target->queue_mutex != NULL) {
        vSemaphoreDelete(target->queue_mutex);
        target->queue_mutex = NULL;
    }
    if (target->playback_mutex != NULL) {
        vSemaphoreDelete(target->playback_mutex);
        target->playback_mutex = NULL;
    }
    if (target->decoder != NULL) {
        (void)esp_opus_dec_close(target->decoder);
    }
    if (target->decode_queue != NULL) {
        vQueueDeleteWithCaps(target->decode_queue);
    }
    if (target->playback_queue != NULL) {
        vQueueDeleteWithCaps(target->playback_queue);
    }
    (void)memset(target, 0, sizeof(*target));
}
