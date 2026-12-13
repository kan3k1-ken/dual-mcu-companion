#include "i2s_audio_backend.h"
#include "i2s_timeout_contract.h"
#include "i2s_slot_contract.h"

#include "driver/i2s_common.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_timer.h"

#include <stddef.h>
#include <stdint.h>

#ifndef COMPANION_S3_HIL_AUDIO_ADMIT
#define COMPANION_S3_HIL_AUDIO_ADMIT 0
#endif

#ifndef COMPANION_S3_PRODUCT_AUDIO_ENABLED
#define COMPANION_S3_PRODUCT_AUDIO_ENABLED 0
#endif

#ifndef COMPANION_S3_HIL_AUDIO_STEREO_DIAGNOSTIC
#define COMPANION_S3_HIL_AUDIO_STEREO_DIAGNOSTIC 0
#endif

static void record_health(atomic_uint_least32_t *event, bool success) {
    const uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    /* Do not stamp an old event as current when a delayed collector sees it. */
    atomic_store_explicit(event, (now_ms & ~(uint32_t)1U) | (success ? 1U : 0U),
                          memory_order_release);
}

static bool create_channels(void *context, void **rx, void **tx) {
    companion_s3_i2s_audio_backend_t *backend = context;
    /* ESP-SR consumes PCM supplied by the application and does not allocate
     * an I2S controller. Match the official Xiaozhi duplex codec on I2S0. */
    i2s_chan_config_t channel_config =
        I2S_CHANNEL_DEFAULT_CONFIG(companion_s3_i2s_controller_id(), I2S_ROLE_MASTER);
    /* Match the official Xiaozhi codec: keep the shared TX clock active by
     * sending zero-filled DMA data whenever no speaker payload is queued. */
    channel_config.auto_clear_after_cb = companion_s3_i2s_idle_tx_zero_fill_required();
    if (backend == NULL || rx == NULL || tx == NULL ||
        i2s_new_channel(&channel_config, &backend->tx, &backend->rx) != ESP_OK) {
        return false;
    }
    *rx = backend->rx;
    *tx = backend->tx;
    ESP_LOGI("s3_i2s", "I2S channels allocated controller=%u rx=%p tx=%p same=%s",
             (unsigned)companion_s3_i2s_controller_id(), (void *)backend->rx, (void *)backend->tx,
             backend->rx == backend->tx ? "true" : "false");
    return true;
}

static bool init_channel(void *context, void *channel) {
    companion_s3_i2s_audio_backend_t *backend = context;
    i2s_chan_handle_t handle = channel;
    if (backend == NULL || handle == NULL) {
        return false;
    }
    esp_err_t status = i2s_channel_init_std_mode(handle, &backend->config);
    ESP_LOGI("s3_i2s", "I2S channel init handle=%p role=%s status=%s", (void *)handle,
             handle == backend->rx ? "rx" : (handle == backend->tx ? "tx" : "unknown"),
             esp_err_to_name(status));
    return status == ESP_OK;
}

static bool enable_channel(void *context, void *channel) {
    (void)context;
    esp_err_t status = channel == NULL ? ESP_ERR_INVALID_ARG : i2s_channel_enable(channel);
    ESP_LOGI("s3_i2s", "I2S channel enable handle=%p status=%s", channel, esp_err_to_name(status));
    return status == ESP_OK;
}

static bool disable_channel(void *context, void *channel) {
    companion_s3_i2s_audio_backend_t *backend = context;
    const bool disabled = channel != NULL && i2s_channel_disable(channel) == ESP_OK;
    if (!disabled && backend != NULL) {
        record_health(
            channel == backend->rx ? &backend->rx_health_event : &backend->tx_health_event, false);
    }
    return disabled;
}

static bool delete_channel(void *context, void *channel) {
    companion_s3_i2s_audio_backend_t *backend = context;
    i2s_chan_handle_t handle = channel;
    if (backend == NULL || handle == NULL || i2s_del_channel(handle) != ESP_OK) {
        return false;
    }
    if (handle == backend->rx) {
        backend->rx = NULL;
    }
    if (handle == backend->tx) {
        backend->tx = NULL;
    }
    return true;
}

static int16_t official_i2s_sample_to_pcm(int32_t sample) {
    /* The connected INMP441 presents its valid 16-bit payload in bits 31..16
     * on this board. The official Xiaozhi codec uses >>12 for a different
     * codec alignment; raw HIL measurements require the board-specific shift. */
    const int32_t value = sample >> 16;
    if (value > INT16_MAX) {
        return INT16_MAX;
    }
    if (value < -INT16_MAX) {
        return (int16_t)-INT16_MAX;
    }
    return (int16_t)value;
}

static const companion_s3_audio_target_ops_t OPS = {
    .create_channels = create_channels,
    .init_rx = init_channel,
    .init_tx = init_channel,
    .enable_rx = enable_channel,
    .enable_tx = enable_channel,
    .disable_rx = disable_channel,
    .disable_tx = disable_channel,
    .delete_channel = delete_channel,
};

bool companion_s3_i2s_audio_backend_physical_binding_released(void) {
    return (COMPANION_S3_PRODUCT_AUDIO_ENABLED != 0) || (COMPANION_S3_HIL_AUDIO_ADMIT != 0);
}

bool companion_s3_i2s_audio_backend_init(companion_s3_i2s_audio_backend_t *backend) {
    if (backend == NULL) {
        return false;
    }
    *backend = (companion_s3_i2s_audio_backend_t){
        .rx = NULL,
        .tx = NULL,
        .config =
            {
                .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(16000),
                /* The historical one-shot right-slot sample was startup residue,
                 * not sustained microphone evidence. The explicit slot selection
                 * below follows official Xiaozhi and the confirmed L/R wiring. */
                // clang-format off
                .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(
                    I2S_DATA_BIT_WIDTH_32BIT, COMPANION_S3_HIL_AUDIO_STEREO_DIAGNOSTIC ? I2S_SLOT_MODE_STEREO
                                                                                         : I2S_SLOT_MODE_MONO),
                // clang-format on
                .gpio_cfg =
                    {
                        .mclk = I2S_GPIO_UNUSED,
                        .bclk = 4,
                        .ws = 5,
                        .dout = 7,
                        .din = 6,
                        .invert_flags =
                            {
                                .mclk_inv = false,
                                .bclk_inv = false,
                                .ws_inv = false,
                            },
                    },
            },
    };
    /* ESP32-S3's standard-mode helper leaves both slots selected even when
     * mono mode is requested. Select the official Xiaozhi left slot for the
     * user-confirmed INMP441 L/R-to-GND wiring. */
    backend->config.slot_cfg.slot_mask =
        (i2s_std_slot_mask_t)companion_s3_i2s_slot_mask_for_capture(
            COMPANION_S3_HIL_AUDIO_STEREO_DIAGNOSTIC != 0);
    atomic_init(&backend->rx_health_event, 0U);
    atomic_init(&backend->tx_health_event, 0U);
    return true;
}

const companion_s3_audio_target_ops_t *companion_s3_i2s_audio_backend_ops(void) { return &OPS; }

bool companion_s3_i2s_audio_backend_read_pcm(void *context, int16_t *pcm, size_t requested_samples,
                                             size_t *received_samples) {
    companion_s3_i2s_audio_backend_t *backend = context;
    int32_t raw[COMPANION_S3_ESP_SR_VOICE_MAX_PCM_SAMPLES * 2U];
    size_t bytes_read = 0U;
    esp_err_t read_result;
    const uint32_t frame_wait_ms = (uint32_t)((requested_samples * 1000U + 15999U) / 16000U) + 20U;

    if (backend == NULL || pcm == NULL || received_samples == NULL || backend->rx == NULL ||
        requested_samples == 0U || requested_samples > COMPANION_S3_ESP_SR_VOICE_MAX_PCM_SAMPLES) {
        return false;
    }
    *received_samples = 0U;
    const size_t raw_samples =
        requested_samples * (COMPANION_S3_HIL_AUDIO_STEREO_DIAGNOSTIC ? 2U : 1U);
    const size_t expected_bytes = raw_samples * sizeof(raw[0]);
    read_result = i2s_channel_read(backend->rx, raw, expected_bytes, &bytes_read,
                                   companion_s3_i2s_api_timeout_ms(frame_wait_ms));
    /* Keep the product runtime alive if a board/package variant reports the
     * channel handles in the opposite order.  The HIL fixture has already
     * proven the electrical path; this bounded fallback only accepts a
     * handle that the driver identifies as an RX channel and never retries
     * indefinitely. */
    if (read_result == ESP_ERR_INVALID_ARG && backend->tx != NULL) {
        bytes_read = 0U;
        read_result = i2s_channel_read(backend->tx, raw, expected_bytes, &bytes_read,
                                       companion_s3_i2s_api_timeout_ms(frame_wait_ms));
        if (read_result == ESP_OK && bytes_read == expected_bytes) {
            ESP_LOGW("s3_i2s", "RX handle order corrected at runtime");
        }
    }
    if (read_result != ESP_OK || bytes_read != expected_bytes) {
        record_health(&backend->rx_health_event, false);
        ESP_LOGW("s3_i2s", "i2s_channel_read failed err=%s bytes=%u expected=%u wait_ms=%u",
                 esp_err_to_name(read_result), (unsigned)bytes_read, (unsigned)expected_bytes,
                 (unsigned)frame_wait_ms);
        return false;
    }
    {
        static uint32_t next_raw_report_ms;
        const uint32_t now_ms = esp_log_timestamp();
        if ((int32_t)(now_ms - next_raw_report_ms) >= 0) {
            int32_t peak_shift12 = 0;
            int32_t peak_shift16 = 0;
            for (size_t index = 0U; index < raw_samples; ++index) {
                const int32_t value12 = raw[index] >> 12;
                const int32_t value16 = raw[index] >> 16;
                const int32_t abs12 = value12 < 0 ? -value12 : value12;
                const int32_t abs16 = value16 < 0 ? -value16 : value16;
                if (abs12 > peak_shift12) {
                    peak_shift12 = abs12;
                }
                if (abs16 > peak_shift16) {
                    peak_shift16 = abs16;
                }
            }
            ESP_LOGI("s3_i2s", "I2S raw peak shift12=%ld shift16=%ld samples=%u",
                     (long)peak_shift12, (long)peak_shift16, (unsigned)raw_samples);
            next_raw_report_ms = now_ms + 1000U;
        }
    }
#if COMPANION_S3_HIL_AUDIO_STEREO_DIAGNOSTIC
    {
        int32_t left_peak = 0;
        int32_t right_peak = 0;
        size_t left_nonzero = 0U;
        size_t right_nonzero = 0U;
        for (size_t index = 0U; index < requested_samples; ++index) {
            const int16_t left_pcm = official_i2s_sample_to_pcm(raw[index * 2U]);
            const int16_t right_pcm = official_i2s_sample_to_pcm(raw[index * 2U + 1U]);
            const int32_t left = left_pcm;
            const int32_t right = right_pcm;
            const int32_t left_abs = left < 0 ? -left : left;
            const int32_t right_abs = right < 0 ? -right : right;
            if (left_abs > left_peak)
                left_peak = left_abs;
            if (right_abs > right_peak)
                right_peak = right_abs;
            if (left != 0)
                ++left_nonzero;
            if (right != 0)
                ++right_nonzero;
            pcm[index] = right_pcm;
        }
        ESP_LOGI("s3_i2s",
                 "HIL stereo slots left_peak=%ld left_nonzero=%u right_peak=%ld right_nonzero=%u",
                 (long)left_peak, (unsigned)left_nonzero, (long)right_peak,
                 (unsigned)right_nonzero);
    }
#else
    for (size_t index = 0U; index < requested_samples; ++index) {
        pcm[index] = official_i2s_sample_to_pcm(raw[index]);
    }
#endif
    *received_samples = requested_samples;
    record_health(&backend->rx_health_event, true);
    return true;
}

bool companion_s3_i2s_audio_backend_write_pcm(void *context, const int16_t *pcm, size_t samples) {
    companion_s3_i2s_audio_backend_t *backend = context;
    int32_t packed[COMPANION_S3_AUDIO_PLAYBACK_MAX_SAMPLES * 2U];
    size_t bytes_written = 0U;
    size_t packed_samples;

    if (backend == NULL || pcm == NULL || samples == 0U || backend->tx == NULL ||
        samples > COMPANION_S3_AUDIO_PLAYBACK_MAX_SAMPLES) {
        ESP_LOGW("s3_i2s", "i2s PCM write precondition failed backend=%p pcm=%p samples=%u tx=%p",
                 (void *)backend, (const void *)pcm, (unsigned)samples,
                 backend == NULL ? NULL : (void *)backend->tx);
        return false;
    }
    packed_samples = samples * (COMPANION_S3_HIL_AUDIO_STEREO_DIAGNOSTIC ? 2U : 1U);
    for (size_t index = 0U; index < samples; ++index) {
        /* The reviewed Philips configuration uses 32-bit slots. The RX path
         * extracts the signed 16-bit payload from bits 31..16; mirror that
         * representation for TX instead of submitting a 16-bit byte stream
         * that would split every slot. */
        const int32_t slot = ((int32_t)pcm[index]) * 65536;
        packed[index * (COMPANION_S3_HIL_AUDIO_STEREO_DIAGNOSTIC ? 2U : 1U)] = slot;
#if COMPANION_S3_HIL_AUDIO_STEREO_DIAGNOSTIC
        packed[index * 2U + 1U] = slot;
#endif
    }
    const size_t expected_bytes = packed_samples * sizeof(packed[0]);
    const esp_err_t status = i2s_channel_write(backend->tx, packed, expected_bytes, &bytes_written,
                                               companion_s3_i2s_api_timeout_ms(500U));
    if (status != ESP_OK || bytes_written != expected_bytes) {
        record_health(&backend->tx_health_event, false);
        ESP_LOGW("s3_i2s", "i2s_channel_write failed err=%s bytes=%u expected=%u tx=%p",
                 esp_err_to_name(status), (unsigned)bytes_written, (unsigned)expected_bytes,
                 (void *)backend->tx);
        return false;
    }
    record_health(&backend->tx_health_event, true);
    return true;
}
