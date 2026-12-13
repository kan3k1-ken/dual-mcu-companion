#include "xiaozhi_opus_audio_uplink_target.h"

#include "esp_audio_types.h"
#include "esp_heap_caps.h"
#include "encoder/impl/esp_opus_enc.h"
#include "esp_log.h"
#include "xiaozhi_wake_audio_preroll.h"

#include <string.h>

static bool encode_pcm_with_encoder(void *encoder, const int16_t *pcm, size_t samples,
                                    uint8_t *opus, size_t opus_capacity, size_t *opus_bytes) {
    esp_audio_enc_in_frame_t input;
    esp_audio_enc_out_frame_t output;

    if (encoder == NULL || pcm == NULL || samples != COMPANION_S3_XIAOZHI_PCM_FRAME_SAMPLES ||
        opus == NULL || opus_capacity != COMPANION_S3_XIAOZHI_OPUS_PACKET_MAX_BYTES ||
        opus_bytes == NULL) {
        return false;
    }
    input = (esp_audio_enc_in_frame_t){
        .buffer = (uint8_t *)pcm,
        .len = (uint32_t)(samples * sizeof(*pcm)),
    };
    output = (esp_audio_enc_out_frame_t){
        .buffer = opus,
        .len = (uint32_t)opus_capacity,
        .encoded_bytes = 0U,
        .pts = 0U,
    };
    if (esp_opus_enc_process(encoder, &input, &output) != ESP_AUDIO_ERR_OK ||
        output.encoded_bytes == 0U || output.encoded_bytes > opus_capacity) {
        return false;
    }
    *opus_bytes = output.encoded_bytes;
    return true;
}

static bool encode_pcm(void *context, const int16_t *pcm, size_t samples, uint8_t *opus,
                       size_t opus_capacity, size_t *opus_bytes) {
    companion_s3_xiaozhi_opus_audio_uplink_target_t *target = context;

    return target != NULL && target->initialized &&
           encode_pcm_with_encoder(target->encoder, pcm, samples, opus, opus_capacity, opus_bytes);
}

typedef struct {
    companion_s3_xiaozhi_opus_audio_uplink_target_t *target;
    void *encoder;
} wake_audio_encode_context_t;

static bool encode_wake_pcm(void *context, const int16_t *pcm, size_t samples, uint8_t *opus,
                            size_t opus_capacity, size_t *opus_bytes) {
    wake_audio_encode_context_t *encoder_context = context;

    return encoder_context != NULL &&
           encode_pcm_with_encoder(encoder_context->encoder, pcm, samples, opus, opus_capacity,
                                   opus_bytes);
}

static bool queue_wake_opus(void *context, const uint8_t *opus, size_t opus_bytes) {
    wake_audio_encode_context_t *encoder_context = context;
    companion_s3_xiaozhi_opus_audio_packet_t packet = {0};

    if (encoder_context == NULL || encoder_context->target == NULL ||
        encoder_context->target->wake_encoded_queue == NULL || opus == NULL || opus_bytes == 0U ||
        opus_bytes > sizeof(packet.bytes)) {
        return false;
    }
    (void)memcpy(packet.bytes, opus, opus_bytes);
    packet.count = opus_bytes;
    companion_s3_xiaozhi_opus_audio_uplink_target_t *target = encoder_context->target;
    while (!atomic_load_explicit(&target->wake_encode_cancel, memory_order_acquire)) {
        if (xQueueSend(target->wake_encoded_queue, &packet, pdMS_TO_TICKS(50U)) == pdPASS) {
            return true;
        }
    }
    return false;
}

static bool queue_encoded_packet(void *context, const uint8_t *opus, size_t opus_bytes) {
    companion_s3_xiaozhi_opus_audio_uplink_target_t *target = context;
    companion_s3_xiaozhi_opus_audio_packet_t packet = {0};
    companion_s3_xiaozhi_opus_audio_packet_t discarded = {0};

    if (target == NULL || !target->initialized || target->encoded_queue == NULL || opus == NULL ||
        opus_bytes == 0U || opus_bytes > sizeof(packet.bytes)) {
        return false;
    }
    (void)memcpy(packet.bytes, opus, opus_bytes);
    packet.count = opus_bytes;
    if (xQueueSend(target->encoded_queue, &packet, 0U) == pdPASS) {
        return true;
    }
    /* The microphone owner must never wait on a slow network sender. At most
     * one oldest packet is discarded before the newest frame is retained. */
    if (xQueueReceive(target->encoded_queue, &discarded, 0U) != pdPASS) {
        return false;
    }
    return xQueueSend(target->encoded_queue, &packet, 0U) == pdPASS;
}

static void reset_capture_stream(companion_s3_xiaozhi_opus_audio_uplink_target_t *target) {
    if (target == NULL || target->encoder == NULL) {
        return;
    }
    companion_s3_xiaozhi_opus_audio_uplink_reset(&target->uplink);
    (void)xQueueReset(target->encoded_queue);
    (void)esp_opus_enc_reset(target->encoder);
}

static void capture_task(void *context) {
    companion_s3_xiaozhi_opus_audio_uplink_target_t *target = context;
    uint32_t applied_epoch = UINT32_MAX;
    int16_t pcm[COMPANION_S3_XIAOZHI_PCM_FRAME_SAMPLES];
    size_t buffered_samples = 0U;
    uint32_t read_count = 0U;

    for (;;) {
        const uint32_t desired_epoch =
            (uint32_t)atomic_load_explicit(&target->session_epoch, memory_order_acquire);
        const bool active = atomic_load_explicit(&target->session_active, memory_order_acquire);
        size_t received_samples = 0U;

        if (desired_epoch != applied_epoch) {
            reset_capture_stream(target);
            applied_epoch = desired_epoch;
            buffered_samples = 0U;
        }
        if (!active) {
            vTaskDelay(pdMS_TO_TICKS(10U));
            continue;
        }
        /* session_active is switched only after listen/start and makes this
         * task the sole RX consumer; ESP-SR is skipped by the main loop for
         * the same interval. Do not gate this handoff on the old arbiter
         * owner, which may still contain the just-finished wake fetch. */
        const size_t read_samples = 160U; /* Official AudioInputTask uses one 10 ms chunk. */
        size_t received_chunk = 0U;
        if (target->capture_packets == 0U && target->capture_failures == 0U &&
            buffered_samples == 0U) {
            ESP_LOGI("xiaozhi", "Opus capture first I2S read begin");
        }
        bool submitted =
            companion_s3_i2s_audio_backend_read_pcm(target->audio, pcm + buffered_samples,
                                                    read_samples, &received_chunk) &&
            received_chunk == read_samples;
        ++read_count;
        if (read_count <= 8U) {
            ESP_LOGI("xiaozhi", "Opus capture read count=%u buffered=%u submitted=%u",
                     (unsigned)read_count, (unsigned)buffered_samples, submitted ? 1U : 0U);
        }
        if (target->capture_packets == 0U && target->capture_failures == 0U &&
            buffered_samples == 0U) {
            ESP_LOGI("xiaozhi", "Opus capture first I2S read end submitted=%u samples=%u",
                     submitted ? 1U : 0U, (unsigned)received_chunk);
        }
        bool frame_queued = false;
        if (submitted) {
            buffered_samples += received_chunk;
            if (buffered_samples == COMPANION_S3_XIAOZHI_PCM_FRAME_SAMPLES) {
                received_samples = buffered_samples;
                ESP_LOGI("xiaozhi", "Opus capture encode begin samples=%u",
                         (unsigned)received_samples);
                frame_queued = companion_s3_xiaozhi_opus_audio_uplink_submit(&target->uplink, pcm,
                                                                             received_samples);
                buffered_samples = 0U;
            }
        }
        if (!submitted ||
            (received_samples == COMPANION_S3_XIAOZHI_PCM_FRAME_SAMPLES && !frame_queued)) {
            target->capture_failures++;
            if (target->capture_failures == 1U || (target->capture_failures % 16U) == 0U) {
                ESP_LOGW("xiaozhi",
                         "Opus capture frame rejected failures=%u received_samples=%u "
                         "arbiter_owner=%u",
                         (unsigned)target->capture_failures, (unsigned)received_chunk,
                         (unsigned)companion_s3_audio_rx_arbiter_owner(target->audio_rx_arbiter));
            }
            vTaskDelay(pdMS_TO_TICKS(1U));
        } else if (frame_queued) {
            target->capture_packets++;
            if (target->capture_packets == 1U || (target->capture_packets % 16U) == 0U) {
                ESP_LOGI("xiaozhi", "Opus capture frame queued packets=%u pending=%u",
                         (unsigned)target->capture_packets,
                         (unsigned)companion_s3_xiaozhi_opus_audio_uplink_pending(&target->uplink));
            }
        }
        /* A successful I2S read and encode can otherwise form a priority-4
         * busy loop
         * that prevents CPU0's idle task from servicing its watchdog. */
        vTaskDelay(1U);
    }
}

static void wake_encode_task(void *context) {
    companion_s3_xiaozhi_opus_audio_uplink_target_t *target = context;
    esp_opus_enc_config_t encoder_config = {
        .sample_rate = ESP_AUDIO_SAMPLE_RATE_16K,
        .channel = ESP_AUDIO_MONO,
        .bits_per_sample = ESP_AUDIO_BIT16,
        .bitrate = ESP_OPUS_BITRATE_AUTO,
        .frame_duration = ESP_OPUS_ENC_FRAME_DURATION_60_MS,
        .application_mode = ESP_OPUS_ENC_APPLICATION_AUDIO,
        .complexity = 0,
        .enable_fec = false,
        .enable_dtx = true,
        .enable_vbr = true,
    };
    wake_audio_encode_context_t encode_context = {0};
    void *encoder = NULL;
    int input_bytes = 0;
    int output_bytes = 0;
    size_t encoded_frames = 0U;
    bool result = false;

    if (!atomic_load_explicit(&target->wake_encode_cancel, memory_order_acquire) &&
        esp_opus_enc_open(&encoder_config, sizeof(encoder_config), &encoder) == ESP_AUDIO_ERR_OK &&
        encoder != NULL &&
        esp_opus_enc_get_frame_size(encoder, &input_bytes, &output_bytes) == ESP_AUDIO_ERR_OK &&
        input_bytes == (int)(COMPANION_S3_XIAOZHI_PCM_FRAME_SAMPLES * sizeof(int16_t)) &&
        output_bytes > 0 && output_bytes <= (int)COMPANION_S3_XIAOZHI_OPUS_PACKET_MAX_BYTES) {
        encode_context = (wake_audio_encode_context_t){
            .target = target,
            .encoder = encoder,
        };
        const size_t expected =
            companion_s3_xiaozhi_wake_audio_cache_size(&target->wake_audio_snapshot) /
            COMPANION_S3_XIAOZHI_PCM_FRAME_SAMPLES;
        result = companion_s3_xiaozhi_wake_audio_preroll_encode(&target->wake_audio_snapshot,
                                                                encode_wake_pcm, queue_wake_opus,
                                                                &encode_context, &encoded_frames) &&
                 encoded_frames == expected;
    }
    if (encoder != NULL) {
        esp_opus_enc_close(encoder);
    }
    atomic_store_explicit(&target->wake_encode_success, result, memory_order_release);
    ESP_LOGI("xiaozhi", "Wake-word Opus worker complete frames=%u result=%u",
             (unsigned)encoded_frames, result ? 1U : 0U);
    /* Keep the WithCaps task alive but suspended until the network owner has
     * consumed the completion boundary and deletes it from another task. IDF
     * requires external deletion for WithCaps allocations; self-deletion can
     * leave the PSRAM stack/TCB pending while the next wake reuses the handle. */
    vTaskSuspend(NULL);
}

bool companion_s3_xiaozhi_opus_audio_uplink_target_init(
    companion_s3_xiaozhi_opus_audio_uplink_target_t *target,
    companion_s3_i2s_audio_backend_t *audio, companion_s3_xiaozhi_target_t *websocket,
    companion_s3_audio_rx_arbiter_t *audio_rx_arbiter) {
    esp_opus_enc_config_t encoder_config = {
        .sample_rate = ESP_AUDIO_SAMPLE_RATE_16K,
        .channel = ESP_AUDIO_MONO,
        .bits_per_sample = ESP_AUDIO_BIT16,
        .bitrate = ESP_OPUS_BITRATE_AUTO,
        .frame_duration = ESP_OPUS_ENC_FRAME_DURATION_60_MS,
        .application_mode = ESP_OPUS_ENC_APPLICATION_AUDIO,
        .complexity = 0,
        .enable_fec = false,
        .enable_dtx = true,
        .enable_vbr = true,
    };
    const companion_s3_xiaozhi_opus_audio_uplink_config_t uplink_config = {
        .context = target,
        .encode = encode_pcm,
        .send = queue_encoded_packet,
    };
    int input_bytes = 0;
    int output_bytes = 0;

    if (target == NULL || audio == NULL || websocket == NULL || audio_rx_arbiter == NULL) {
        return false;
    }
    (void)memset(target, 0, sizeof(*target));
    target->audio = audio;
    target->websocket = websocket;
    target->audio_rx_arbiter = audio_rx_arbiter;
    target->encoded_queue =
        xQueueCreateStatic(COMPANION_S3_XIAOZHI_OPUS_UPLINK_QUEUE_CAPACITY,
                           sizeof(companion_s3_xiaozhi_opus_audio_packet_t),
                           target->encoded_queue_storage, &target->encoded_queue_control);
    target->wake_encoded_queue = xQueueCreateWithCaps(
        COMPANION_S3_XIAOZHI_WAKE_ENCODE_QUEUE_CAPACITY,
        sizeof(companion_s3_xiaozhi_opus_audio_packet_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (target->encoded_queue == NULL || target->wake_encoded_queue == NULL ||
        esp_opus_enc_open(&encoder_config, sizeof(encoder_config), &target->encoder) !=
            ESP_AUDIO_ERR_OK ||
        target->encoder == NULL ||
        esp_opus_enc_get_frame_size(target->encoder, &input_bytes, &output_bytes) !=
            ESP_AUDIO_ERR_OK ||
        input_bytes != (int)(COMPANION_S3_XIAOZHI_PCM_FRAME_SAMPLES * sizeof(int16_t)) ||
        output_bytes <= 0 || output_bytes > (int)COMPANION_S3_XIAOZHI_OPUS_PACKET_MAX_BYTES) {
        companion_s3_xiaozhi_opus_audio_uplink_target_deinit(target);
        return false;
    }
    target->initialized = true;
    atomic_init(&target->session_active, false);
    atomic_init(&target->session_epoch, 1U);
    atomic_init(&target->wake_encode_cancel, false);
    atomic_init(&target->wake_encode_success, false);
    if (!companion_s3_xiaozhi_opus_audio_uplink_init(&target->uplink, &uplink_config)) {
        companion_s3_xiaozhi_opus_audio_uplink_target_deinit(target);
        return false;
    }
    if (xTaskCreateWithCaps(capture_task, "xz_opus_rx",
                            COMPANION_S3_XIAOZHI_OPUS_UPLINK_TASK_STACK_WORDS, target, 4U,
                            &target->capture_task, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS) {
        companion_s3_xiaozhi_opus_audio_uplink_target_deinit(target);
        return false;
    }
    return true;
}

void companion_s3_xiaozhi_opus_audio_uplink_target_set_session_active(
    companion_s3_xiaozhi_opus_audio_uplink_target_t *target, bool active) {
    bool current;

    if (target == NULL || !target->initialized) {
        return;
    }
    current = atomic_load_explicit(&target->session_active, memory_order_acquire);
    if (current != active) {
        atomic_store_explicit(&target->session_active, active, memory_order_release);
        (void)atomic_fetch_add_explicit(&target->session_epoch, 1U, memory_order_acq_rel);
    }
}

bool companion_s3_xiaozhi_opus_audio_uplink_target_is_session_active(
    const companion_s3_xiaozhi_opus_audio_uplink_target_t *target) {
    return target != NULL && target->initialized &&
           atomic_load_explicit(&target->session_active, memory_order_acquire);
}

bool companion_s3_xiaozhi_opus_audio_uplink_target_drain_one(
    companion_s3_xiaozhi_opus_audio_uplink_target_t *target) {
    companion_s3_xiaozhi_opus_audio_packet_t packet;

    if (target == NULL || !target->initialized) {
        return false;
    }
    if (!companion_s3_xiaozhi_opus_audio_uplink_target_is_session_active(target) ||
        !companion_s3_xiaozhi_target_accepts_opus_uplink(target->websocket) ||
        !companion_s3_xiaozhi_target_can_queue(target->websocket)) {
        return true;
    }
    /* The capture task submits encoded frames to the uplink ring. Materialize
     * at most one frame into the RTOS queue before handing it to the network
     * owner; reading encoded_queue directly here would never send anything. */
    if (companion_s3_xiaozhi_opus_audio_uplink_pending(&target->uplink) == 0U) {
        return true;
    }
    if (!companion_s3_xiaozhi_opus_audio_uplink_drain_one(&target->uplink) ||
        xQueueReceive(target->encoded_queue, &packet, 0U) != pdPASS) {
        return false;
    }
    return companion_s3_xiaozhi_target_send_opus(target->websocket, packet.bytes, packet.count);
}

static bool start_wake_encoder(companion_s3_xiaozhi_opus_audio_uplink_target_t *target,
                               companion_s3_xiaozhi_wake_audio_cache_t *cache) {
    const size_t samples = companion_s3_xiaozhi_wake_audio_cache_size(cache);
    int16_t *pcm = heap_caps_malloc(samples * sizeof(*pcm), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);

    if (pcm == NULL ||
        companion_s3_xiaozhi_wake_audio_cache_read(cache, 0U, pcm, samples) != samples) {
        heap_caps_free(pcm);
        return false;
    }
    target->wake_audio_snapshot = (companion_s3_xiaozhi_wake_audio_cache_t){
        .storage = pcm,
        .capacity = samples,
        .size = samples,
        .initialized = true,
    };
    (void)xQueueReset(target->wake_encoded_queue);
    atomic_store_explicit(&target->wake_encode_cancel, false, memory_order_release);
    if (xTaskCreateWithCaps(
            wake_encode_task, "encode_wake_word", COMPANION_S3_XIAOZHI_WAKE_ENCODE_TASK_STACK_BYTES,
            target, 2U, &target->wake_encode_task, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS) {
        heap_caps_free(pcm);
        target->wake_audio_snapshot = (companion_s3_xiaozhi_wake_audio_cache_t){0};
        return false;
    }
    companion_s3_xiaozhi_wake_audio_cache_clear(cache);
    return true;
}

static void reap_wake_encoder(companion_s3_xiaozhi_opus_audio_uplink_target_t *target) {
    vTaskDeleteWithCaps(target->wake_encode_task);
    target->wake_encode_task = NULL;
    heap_caps_free(target->wake_audio_snapshot.storage);
    target->wake_audio_snapshot = (companion_s3_xiaozhi_wake_audio_cache_t){0};
}

xiaozhi_wake_progress_t companion_s3_xiaozhi_opus_audio_uplink_target_step_wake(
    companion_s3_xiaozhi_opus_audio_uplink_target_t *target, companion_s3_xiaozhi_target_t *ws,
    companion_s3_xiaozhi_wake_audio_cache_t *cache, bool requested, const char *wake_word,
    uint32_t now_ms) {
    const uint32_t epoch =
        ws != NULL && ws->transport != NULL ? xiaozhi_tx_desired_epoch(ws->transport) : 0U;

    if (!requested || epoch == 0U ||
        (target->wake_phase != XIAOZHI_WAKE_IDLE && target->wake_epoch != epoch)) {
        target->wake_phase = XIAOZHI_WAKE_IDLE;
        if (target->wake_encode_task != NULL) {
            atomic_store_explicit(&target->wake_encode_cancel, true, memory_order_release);
            if (eTaskGetState(target->wake_encode_task) == eSuspended) {
                reap_wake_encoder(target);
            }
        }
        return XIAOZHI_WAKE_WAIT;
    }
    if (target->wake_phase == XIAOZHI_WAKE_CONFIRM) {
        if (target->wake_listen_starts == ws->listen_starts) {
            return XIAOZHI_WAKE_WAIT;
        }
        target->wake_phase = XIAOZHI_WAKE_IDLE;
        return XIAOZHI_WAKE_SENT;
    }
    if (!companion_s3_xiaozhi_target_can_queue(ws) ||
        ws->session.state != COMPANION_S3_XIAOZHI_SESSION_READY) {
        return XIAOZHI_WAKE_WAIT;
    }
    if (target->wake_phase == XIAOZHI_WAKE_IDLE) {
        if (target->wake_encode_task != NULL) {
            if (eTaskGetState(target->wake_encode_task) != eSuspended) {
                return XIAOZHI_WAKE_WAIT;
            }
            reap_wake_encoder(target);
        }
        target->wake_epoch = epoch;
        target->wake_packets = 0U;
        const size_t samples = companion_s3_xiaozhi_wake_audio_cache_size(cache);
        if (samples >= COMPANION_S3_XIAOZHI_PCM_FRAME_SAMPLES) {
            if (!target->initialized || !start_wake_encoder(target, cache)) {
                return XIAOZHI_WAKE_FAILED;
            }
            target->wake_phase = XIAOZHI_WAKE_PREROLL;
            return XIAOZHI_WAKE_WAIT;
        }
        ESP_LOGW("xiaozhi", "Xiaozhi wake preroll unavailable samples=%u; using listen/start",
                 (unsigned)samples);
        target->wake_phase = XIAOZHI_WAKE_START;
    }
    if (target->wake_phase == XIAOZHI_WAKE_PREROLL) {
        companion_s3_xiaozhi_opus_audio_packet_t packet;
        const bool worker_complete = eTaskGetState(target->wake_encode_task) == eSuspended;
        if (xQueueReceive(target->wake_encoded_queue, &packet, 0U) == pdPASS) {
            if (!companion_s3_xiaozhi_target_send_opus(ws, packet.bytes, packet.count)) {
                return XIAOZHI_WAKE_FAILED;
            }
            target->wake_packets++;
            return XIAOZHI_WAKE_WAIT;
        }
        if (!worker_complete) {
            return XIAOZHI_WAKE_WAIT;
        }
        const bool ok = atomic_load_explicit(&target->wake_encode_success, memory_order_acquire) &&
                        target->wake_packets > 0U;
        reap_wake_encoder(target);
        ESP_LOGI("xiaozhi", "Xiaozhi wake preroll packets=%u sent=%u",
                 (unsigned)target->wake_packets, ok ? 1U : 0U);
        if (!ok || !companion_s3_xiaozhi_target_send_wake_detected(ws, wake_word, true, now_ms)) {
            return XIAOZHI_WAKE_FAILED;
        }
        target->wake_phase = XIAOZHI_WAKE_START;
        return XIAOZHI_WAKE_WAIT;
    }
    target->wake_listen_starts = ws->listen_starts;
    if (!companion_s3_xiaozhi_target_send_listen_start(ws, now_ms)) {
        return XIAOZHI_WAKE_FAILED;
    }
    target->wake_phase = XIAOZHI_WAKE_CONFIRM;
    return XIAOZHI_WAKE_WAIT;
}

void companion_s3_xiaozhi_opus_audio_uplink_target_deinit(
    companion_s3_xiaozhi_opus_audio_uplink_target_t *target) {
    if (target == NULL) {
        return;
    }
    if (target->wake_encode_task != NULL) {
        atomic_store_explicit(&target->wake_encode_cancel, true, memory_order_release);
        /* Deinitialization is normally only initialization rollback; the
         * active worker is canceled and reaped through step_wake. */
        if (eTaskGetState(target->wake_encode_task) != eSuspended) {
            return;
        }
        reap_wake_encoder(target);
    }
    if (target->capture_task != NULL) {
        vTaskDeleteWithCaps(target->capture_task);
    }
    if (target->wake_encoded_queue != NULL) {
        vQueueDeleteWithCaps(target->wake_encoded_queue);
    }
    if (target->encoder != NULL) {
        esp_opus_enc_close(target->encoder);
    }
    (void)memset(target, 0, sizeof(*target));
}
