#include "esp_sr_voice_model_backend.h"

#include <stddef.h>
#include <string.h>

#include "esp_mn_iface.h"
#include "esp_mn_models.h"
#include "esp_mn_speech_commands.h"
#include "esp_afe_sr_iface.h"
#include "esp_afe_sr_models.h"
#include "esp_wn_iface.h"
#include "esp_wn_models.h"
#include "model_path.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"

#define WAKE_AUDIO_CACHE_TAG "s3_sr"

static bool valid_config(const companion_s3_esp_sr_voice_model_config_t *config) {
    if (config == NULL || config->bindings == NULL || config->command_phrases == NULL ||
        config->command_count == 0U || config->command_count > COMPANION_S3_ESP_SR_MAX_COMMANDS ||
        config->minimum_confidence_milli > 1000U || config->command_window_ms == 0U ||
        config->command_detection_threshold < 0.0F || config->command_detection_threshold > 1.0F) {
        return false;
    }
    for (size_t index = 0U; index < config->command_count; ++index) {
        if (config->command_phrases[index] == NULL || config->command_phrases[index][0] == '\0') {
            return false;
        }
    }
    return true;
}

static void clear_event(companion_s3_esp_sr_voice_event_t *event) {
    if (event != NULL) {
        *event = (companion_s3_esp_sr_voice_event_t){
            .kind = COMPANION_S3_ESP_SR_VOICE_EVENT_NONE,
            .intent = COMPANION_INTENT_COUNT,
            .confidence_milli = 0U,
        };
    }
}

static bool append_samples(int16_t *buffer, size_t *buffered, size_t capacity, const int16_t *pcm,
                           size_t samples) {
    if (buffer == NULL || buffered == NULL || pcm == NULL || samples == 0U ||
        *buffered > capacity || samples > capacity - *buffered) {
        return false;
    }
    (void)memcpy(&buffer[*buffered], pcm, samples * sizeof(pcm[0]));
    *buffered += samples;
    return true;
}

static uint16_t confidence_to_milli(float probability) {
    if (probability <= 0.0F) {
        return 0U;
    }
    if (probability >= 1.0F) {
        return 1000U;
    }
    return (uint16_t)(probability * 1000.0F + 0.5F);
}

static void log_voice_psram(const char *stage) {
    const uint32_t caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
    ESP_LOGI(WAKE_AUDIO_CACHE_TAG, "ESP-SR PSRAM stage=%s free=%u largest=%u", stage,
             (unsigned)heap_caps_get_free_size(caps),
             (unsigned)heap_caps_get_largest_free_block(caps));
}

static bool register_multinet_commands(const companion_s3_esp_sr_voice_model_config_t *config) {
    if (esp_mn_commands_clear() != ESP_OK) {
        ESP_LOGE(WAKE_AUDIO_CACHE_TAG, "MultiNet command table unavailable");
        return false;
    }
    for (size_t index = 0U; index < config->command_count; ++index) {
        const int command_id = (int)config->bindings[index].model_command_id;
        if (esp_mn_commands_add(command_id, config->command_phrases[index]) != ESP_OK) {
            ESP_LOGE(WAKE_AUDIO_CACHE_TAG, "MultiNet rejected command id=%d", command_id);
            return false;
        }
    }
    for (size_t index = 0U; index < config->command_count; ++index) {
        const esp_mn_phrase_t *phrase = esp_mn_commands_get_from_index((int)index);
        if (phrase == NULL || phrase->string == NULL ||
            phrase->command_id != (int)config->bindings[index].model_command_id ||
            strcmp(phrase->string, config->command_phrases[index]) != 0) {
            ESP_LOGE(WAKE_AUDIO_CACHE_TAG, "MultiNet command readback mismatch at index=%u",
                     (unsigned)index);
            return false;
        }
    }
    const esp_mn_error_t *errors = esp_mn_commands_update();
    if (errors != NULL) {
        ESP_LOGE(WAKE_AUDIO_CACHE_TAG, "MultiNet graph rejected %d commands", (int)errors->num);
        return false;
    }
    ESP_LOGI(WAKE_AUDIO_CACHE_TAG, "MultiNet command table ready count=%u",
             (unsigned)config->command_count);
    return true;
}

void companion_s3_esp_sr_voice_model_backend_deinit(
    companion_s3_esp_sr_voice_model_backend_t *backend) {
    esp_wn_iface_t *wakenet;
    esp_mn_iface_t *multinet;
    const esp_afe_sr_iface_t *afe;

    if (backend == NULL) {
        return;
    }
    wakenet = backend->wakenet_interface;
    multinet = backend->multinet_interface;
    afe = backend->afe_interface;
    if (afe != NULL && backend->afe_data != NULL) {
        afe->destroy(backend->afe_data);
    }
    if (wakenet != NULL && backend->wakenet_data != NULL) {
        wakenet->destroy(backend->wakenet_data);
    }
    if (multinet != NULL && backend->multinet_data != NULL) {
        multinet->destroy(backend->multinet_data);
    }
    if (backend->models != NULL) {
        esp_srmodel_deinit(backend->models);
    }
    if (backend->wake_audio_cache_storage != NULL) {
        heap_caps_free(backend->wake_audio_cache_storage);
    }
    *backend = (companion_s3_esp_sr_voice_model_backend_t){
        .state = COMPANION_S3_ESP_SR_VOICE_MODEL_UNAVAILABLE,
    };
}

bool companion_s3_esp_sr_voice_model_backend_init(
    companion_s3_esp_sr_voice_model_backend_t *backend,
    const companion_s3_esp_sr_voice_model_config_t *config) {
    char *wakenet_name;
    char *multinet_name;
    esp_wn_iface_t *wakenet;
    esp_mn_iface_t *multinet;
    srmodel_list_t *models;
    afe_config_t *afe_config;
    const esp_afe_sr_iface_t *afe;

    if (backend == NULL || !valid_config(config)) {
        ESP_LOGE(WAKE_AUDIO_CACHE_TAG, "ESP-SR init failed: invalid configuration");
        return false;
    }
    (void)memset(backend, 0, sizeof(*backend));
    backend->afe_last_logged_wakeup_state = -1;
    backend->config = *config;
    if (!companion_s3_esp_sr_voice_model_contract_init(&backend->contract, config->bindings,
                                                       config->command_count,
                                                       config->minimum_confidence_milli)) {
        ESP_LOGE(WAKE_AUDIO_CACHE_TAG, "ESP-SR init failed: command bindings");
        backend->state = COMPANION_S3_ESP_SR_VOICE_MODEL_FAULT;
        return false;
    }
    models = esp_srmodel_init(
        config->model_partition_label == NULL ? "model" : config->model_partition_label);
    if (models == NULL || models->num <= 0) {
        ESP_LOGE(WAKE_AUDIO_CACHE_TAG, "ESP-SR init failed: model partition");
        if (models != NULL) {
            esp_srmodel_deinit(models);
        }
        backend->state = COMPANION_S3_ESP_SR_VOICE_MODEL_FAULT;
        return false;
    }
    backend->models = models;
    for (int index = 0; index < models->num; ++index) {
        ESP_LOGI(WAKE_AUDIO_CACHE_TAG, "ESP-SR available model=%s", models->model_name[index]);
    }
    wakenet_name = esp_srmodel_filter(models, ESP_WN_PREFIX, NULL);
    multinet_name = esp_srmodel_filter(models, ESP_MN_PREFIX,
                                       config->language == NULL ? "cn" : config->language);
    if (wakenet_name == NULL || multinet_name == NULL) {
        ESP_LOGE(WAKE_AUDIO_CACHE_TAG, "ESP-SR init failed: wake=%s command=%s language=%s",
                 wakenet_name == NULL ? "missing" : wakenet_name,
                 multinet_name == NULL ? "missing" : multinet_name,
                 config->language == NULL ? "cn" : config->language);
        companion_s3_esp_sr_voice_model_backend_deinit(backend);
        backend->state = COMPANION_S3_ESP_SR_VOICE_MODEL_FAULT;
        return false;
    }
    wakenet = (esp_wn_iface_t *)esp_wn_handle_from_name(wakenet_name);
    multinet = esp_mn_handle_from_name(multinet_name);
    if (wakenet == NULL || multinet == NULL) {
        ESP_LOGE(WAKE_AUDIO_CACHE_TAG, "ESP-SR init failed: unsupported wake=%s command=%s",
                 wakenet_name, multinet_name);
        companion_s3_esp_sr_voice_model_backend_deinit(backend);
        backend->state = COMPANION_S3_ESP_SR_VOICE_MODEL_FAULT;
        return false;
    }
    backend->wakenet_interface = wakenet;
    backend->multinet_interface = multinet;
    log_voice_psram("before_multinet");
    backend->multinet_data = multinet->create(multinet_name, (int)config->command_window_ms);
    if (backend->multinet_data == NULL) {
        ESP_LOGE(WAKE_AUDIO_CACHE_TAG, "ESP-SR init failed: MultiNet create model=%s",
                 multinet_name);
        companion_s3_esp_sr_voice_model_backend_deinit(backend);
        backend->state = COMPANION_S3_ESP_SR_VOICE_MODEL_FAULT;
        return false;
    }
    multinet->set_det_threshold(backend->multinet_data, config->command_detection_threshold);
    if (!register_multinet_commands(config)) {
        ESP_LOGW(WAKE_AUDIO_CACHE_TAG, "MultiNet disabled; preserving WakeNet");
        multinet->destroy(backend->multinet_data);
        backend->multinet_data = NULL;
        backend->multinet_interface = NULL;
    }
    log_voice_psram("after_multinet");
    afe_config = afe_config_init("M", models, AFE_TYPE_VC, AFE_MODE_HIGH_PERF);
    if (afe_config == NULL) {
        ESP_LOGE(WAKE_AUDIO_CACHE_TAG, "ESP-SR init failed: AFE configuration");
        companion_s3_esp_sr_voice_model_backend_deinit(backend);
        backend->state = COMPANION_S3_ESP_SR_VOICE_MODEL_FAULT;
        return false;
    }
    afe_config->aec_init = false;
    afe_config->ns_init = false;
    afe_config->vad_init = false;
    afe_config->agc_init = false;
    afe_config->wakenet_init = true;
    afe_config->wakenet_model_name = wakenet_name;
    afe_config->memory_alloc_mode = AFE_MEMORY_ALLOC_MORE_PSRAM;
    afe = esp_afe_handle_from_config(afe_config);
    backend->afe_interface = (void *)afe;
    if (afe != NULL) {
        backend->afe_data = (void *)afe->create_from_config(afe_config);
    }
    afe_config_free(afe_config);
    if (backend->afe_interface == NULL || backend->afe_data == NULL) {
        ESP_LOGE(WAKE_AUDIO_CACHE_TAG, "ESP-SR init failed: AFE create");
        companion_s3_esp_sr_voice_model_backend_deinit(backend);
        backend->state = COMPANION_S3_ESP_SR_VOICE_MODEL_FAULT;
        return false;
    }
    /* Match official Xiaozhi lifecycle: construct the AFE with WakeNet
     * disabled, then enable it from the active listening path. */
    if (afe->disable_wakenet != NULL) {
        (void)afe->disable_wakenet((esp_afe_sr_data_t *)backend->afe_data);
    }
    backend->sample_rate_hz = (uint32_t)afe->get_samp_rate((esp_afe_sr_data_t *)backend->afe_data);
    backend->wakenet_chunk_samples =
        (size_t)afe->get_feed_chunksize((esp_afe_sr_data_t *)backend->afe_data);
    if (backend->multinet_data != NULL) {
        backend->multinet_chunk_samples =
            (size_t)multinet->get_samp_chunksize(backend->multinet_data);
    }
    ESP_LOGI("s3_sr", "ESP-SR audio shape rate=%u wake_chunk=%u multi_chunk=%u",
             (unsigned)backend->sample_rate_hz, (unsigned)backend->wakenet_chunk_samples,
             (unsigned)backend->multinet_chunk_samples);
    if (backend->sample_rate_hz != 16000U || backend->wakenet_chunk_samples == 0U ||
        (backend->multinet_data != NULL && backend->multinet_chunk_samples == 0U)) {
        ESP_LOGE(WAKE_AUDIO_CACHE_TAG, "ESP-SR init failed: unsupported audio shape");
        companion_s3_esp_sr_voice_model_backend_deinit(backend);
        backend->state = COMPANION_S3_ESP_SR_VOICE_MODEL_FAULT;
        return false;
    }
    /* Match the official WakeWordAudioCache allocation. A missing PSRAM
     * buffer disables only preroll; WakeNet and ordinary voice remain usable
     * through the bounded no-preroll fallback. */
    backend->wake_audio_cache_storage =
        heap_caps_malloc(COMPANION_S3_XIAOZHI_WAKE_AUDIO_CACHE_SAMPLES * sizeof(int16_t),
                         MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (backend->wake_audio_cache_storage == NULL ||
        !companion_s3_xiaozhi_wake_audio_cache_init(
            &backend->wake_audio_cache, backend->wake_audio_cache_storage,
            COMPANION_S3_XIAOZHI_WAKE_AUDIO_CACHE_SAMPLES)) {
        ESP_LOGW(WAKE_AUDIO_CACHE_TAG,
                 "wake-word PSRAM cache unavailable; preroll upload disabled");
        if (backend->wake_audio_cache_storage != NULL) {
            heap_caps_free(backend->wake_audio_cache_storage);
            backend->wake_audio_cache_storage = NULL;
        }
    } else {
        backend->wake_audio_cache_ready = true;
        backend->wake_audio_capture_enabled = true;
        ESP_LOGI(WAKE_AUDIO_CACHE_TAG, "wake-word cache ready samples=%u",
                 (unsigned)COMPANION_S3_XIAOZHI_WAKE_AUDIO_CACHE_SAMPLES);
    }
    log_voice_psram("ready");
    backend->state = COMPANION_S3_ESP_SR_VOICE_MODEL_READY;
    return true;
}

static int fetch_afe_frame(companion_s3_esp_sr_voice_model_backend_t *backend, const int16_t *pcm,
                           size_t samples) {
    const esp_afe_sr_iface_t *afe;
    afe_fetch_result_t *result;
    size_t output_samples;

    if (backend == NULL || pcm == NULL || samples == 0U || backend->afe_interface == NULL ||
        backend->afe_data == NULL) {
        return -1;
    }
    backend->afe_pcm_samples = 0U;
    afe = (const esp_afe_sr_iface_t *)backend->afe_interface;
    if (!backend->afe_wakeup_enabled && afe->enable_wakenet != NULL) {
        const int enable_result = afe->enable_wakenet((esp_afe_sr_data_t *)backend->afe_data);
        ESP_LOGI("s3_sr", "AFE enable_wakenet result=%d", enable_result);
        if (enable_result > 0) {
            backend->afe_wakeup_enabled = true;
        }
    }
    if (samples > sizeof(backend->afe_feed_pcm) / sizeof(backend->afe_feed_pcm[0]) -
                      backend->afe_feed_pcm_samples) {
        return -1;
    }
    (void)memcpy(&backend->afe_feed_pcm[backend->afe_feed_pcm_samples], pcm,
                 samples * sizeof(pcm[0]));
    backend->afe_feed_pcm_samples += samples;
    const size_t feed_samples =
        (size_t)afe->get_feed_chunksize((esp_afe_sr_data_t *)backend->afe_data);
    if (feed_samples == 0U || backend->afe_feed_pcm_samples < feed_samples) {
        return 0;
    }
    if (afe->feed((esp_afe_sr_data_t *)backend->afe_data, backend->afe_feed_pcm) < 0) {
        return -1;
    }
    backend->afe_feed_pcm_samples -= feed_samples;
    if (backend->afe_feed_pcm_samples > 0U) {
        (void)memmove(backend->afe_feed_pcm, &backend->afe_feed_pcm[feed_samples],
                      backend->afe_feed_pcm_samples * sizeof(backend->afe_feed_pcm[0]));
    }
    result = afe->fetch_with_delay((esp_afe_sr_data_t *)backend->afe_data, pdMS_TO_TICKS(100));
    if (result == NULL || result->ret_value == ESP_FAIL || result->data == NULL ||
        result->data_size <= 0) {
        return -1;
    }
    output_samples = (size_t)result->data_size / sizeof(int16_t);
    if (output_samples > COMPANION_S3_ESP_SR_VOICE_MAX_PCM_SAMPLES) {
        return -1;
    }
    (void)memcpy(backend->afe_pcm, result->data, output_samples * sizeof(int16_t));
    backend->afe_pcm_samples = output_samples;
    if (backend->wake_audio_cache_ready && backend->wake_audio_capture_enabled &&
        !companion_s3_xiaozhi_wake_audio_cache_store(&backend->wake_audio_cache, backend->afe_pcm,
                                                     output_samples)) {
        ESP_LOGW(WAKE_AUDIO_CACHE_TAG, "wake-word PCM cache store rejected samples=%u",
                 (unsigned)output_samples);
    }
    backend->afe_wakeup_state = result->wakeup_state;
    if (backend->afe_wakeup_state != backend->afe_last_logged_wakeup_state) {
        ESP_LOGI("s3_sr", "AFE wake state=%d wake_word_index=%d volume_db=%.2f",
                 backend->afe_wakeup_state, result->wake_word_index, (double)result->data_volume);
        backend->afe_last_logged_wakeup_state = backend->afe_wakeup_state;
    }
    return 1;
}

bool companion_s3_esp_sr_voice_model_backend_detect_wake(
    companion_s3_esp_sr_voice_model_backend_t *backend, const int16_t *pcm, size_t samples,
    companion_s3_esp_sr_voice_event_t *event) {
    clear_event(event);
    if (backend == NULL || event == NULL || pcm == NULL || samples == 0U ||
        samples > COMPANION_S3_ESP_SR_VOICE_MAX_PCM_SAMPLES ||
        backend->state != COMPANION_S3_ESP_SR_VOICE_MODEL_READY ||
        backend->wakenet_chunk_samples == 0U) {
        ESP_LOGW("s3_sr", "wake detect rejected backend=%p state=%u pcm=%p samples=%u chunk=%u",
                 (void *)backend, backend == NULL ? 0U : (unsigned)backend->state, (void *)pcm,
                 (unsigned)samples,
                 backend == NULL ? 0U : (unsigned)backend->wakenet_chunk_samples);
        return false;
    }
    const int afe_status = fetch_afe_frame(backend, pcm, samples);
    if (afe_status < 0) {
        return false;
    }
    if (afe_status == 0) {
        return true;
    }
    if (backend->afe_wakeup_state != WAKENET_DETECTED) {
        return true;
    }
    ESP_LOGI("s3_sr", "wake event detected result=%d", backend->afe_wakeup_state);
    backend->multinet_pcm_samples = 0U;
    esp_mn_iface_t *multinet = backend->multinet_interface;
    if (multinet != NULL && backend->multinet_data != NULL && multinet->clean != NULL) {
        multinet->clean(backend->multinet_data);
    }
    backend->wake_audio_capture_enabled = false;
    event->kind = COMPANION_S3_ESP_SR_VOICE_EVENT_WAKE;
    event->intent = COMPANION_INTENT_COUNT;
    event->confidence_milli = 1000U;
    return true;
}

bool companion_s3_esp_sr_voice_model_backend_detect_command(
    companion_s3_esp_sr_voice_model_backend_t *backend, const int16_t *pcm, size_t samples,
    companion_s3_esp_sr_voice_event_t *event) {
    esp_mn_iface_t *multinet;

    clear_event(event);
    if (backend == NULL || event == NULL || pcm == NULL || samples == 0U ||
        samples > COMPANION_S3_ESP_SR_VOICE_MAX_PCM_SAMPLES ||
        backend->state != COMPANION_S3_ESP_SR_VOICE_MODEL_READY) {
        return false;
    }
    if (backend->multinet_data == NULL && backend->multinet_interface == NULL) {
        /* A missing command table must not terminate WakeNet or cloud audio. */
        return true;
    }
    if (backend->multinet_chunk_samples == 0U ||
        backend->multinet_chunk_samples > COMPANION_S3_ESP_SR_VOICE_MAX_PCM_SAMPLES ||
        backend->multinet_pcm_samples >= backend->multinet_chunk_samples ||
        backend->multinet_interface == NULL || backend->multinet_data == NULL) {
        return false;
    }
    const int afe_status = fetch_afe_frame(backend, pcm, samples);
    if (afe_status < 0) {
        backend->multinet_pcm_samples = 0U;
        return false;
    }
    if (afe_status == 0) {
        return true;
    }
    multinet = backend->multinet_interface;
    /* AFE and MultiNet may use different frame sizes. Fill and consume one
     * model frame at a time so every fresh sample is submitted exactly once. */
    for (size_t offset = 0U; offset < backend->afe_pcm_samples;) {
        const size_t needed = backend->multinet_chunk_samples - backend->multinet_pcm_samples;
        const size_t remaining = backend->afe_pcm_samples - offset;
        const size_t copied = remaining < needed ? remaining : needed;
        if (!append_samples(backend->multinet_pcm, &backend->multinet_pcm_samples,
                            backend->multinet_chunk_samples, &backend->afe_pcm[offset], copied)) {
            backend->multinet_pcm_samples = 0U;
            return false;
        }
        offset += copied;
        if (backend->multinet_pcm_samples < backend->multinet_chunk_samples) {
            continue;
        }
        const esp_mn_state_t state =
            multinet->detect(backend->multinet_data, backend->multinet_pcm);
        backend->multinet_pcm_samples = 0U;
        if (state == ESP_MN_STATE_TIMEOUT) {
            multinet->clean(backend->multinet_data);
            return true;
        }
        if (state != ESP_MN_STATE_DETECTED) {
            continue;
        }
        esp_mn_results_t *result = multinet->get_results(backend->multinet_data);
        if (result == NULL) {
            multinet->clean(backend->multinet_data);
            backend->state = COMPANION_S3_ESP_SR_VOICE_MODEL_FAULT;
            return false;
        }
        for (int index = 0; index < result->num; ++index) {
            if (companion_s3_esp_sr_voice_model_contract_accept_command(
                    &backend->contract, (uint16_t)result->command_id[index],
                    confidence_to_milli(result->prob[index]), event)) {
                ESP_LOGI("s3_sr", "command event accepted id=%d confidence_milli=%u",
                         result->command_id[index], (unsigned)event->confidence_milli);
                multinet->clean(backend->multinet_data);
                return true;
            }
        }
        multinet->clean(backend->multinet_data);
        return true;
    }
    return true;
}

bool companion_s3_esp_sr_voice_model_backend_reset_stream(
    companion_s3_esp_sr_voice_model_backend_t *backend) {
    const esp_afe_sr_iface_t *afe;
    esp_mn_iface_t *multinet;

    if (backend == NULL || backend->state != COMPANION_S3_ESP_SR_VOICE_MODEL_READY ||
        backend->afe_interface == NULL || backend->afe_data == NULL) {
        return false;
    }
    afe = (const esp_afe_sr_iface_t *)backend->afe_interface;
    if (afe->reset_buffer != NULL &&
        afe->reset_buffer((esp_afe_sr_data_t *)backend->afe_data) < 0) {
        return false;
    }
    backend->afe_feed_pcm_samples = 0U;
    backend->afe_pcm_samples = 0U;
    backend->multinet_pcm_samples = 0U;
    if (backend->wake_audio_cache_ready) {
        companion_s3_xiaozhi_wake_audio_cache_clear(&backend->wake_audio_cache);
        backend->wake_audio_capture_enabled = true;
    }
    multinet = (esp_mn_iface_t *)backend->multinet_interface;
    if (multinet != NULL && backend->multinet_data != NULL && multinet->clean != NULL) {
        multinet->clean(backend->multinet_data);
    }
    return true;
}

companion_s3_xiaozhi_wake_audio_cache_t *companion_s3_esp_sr_voice_model_backend_wake_audio_cache(
    companion_s3_esp_sr_voice_model_backend_t *backend) {
    if (backend == NULL || !backend->wake_audio_cache_ready) {
        return NULL;
    }
    return &backend->wake_audio_cache;
}
