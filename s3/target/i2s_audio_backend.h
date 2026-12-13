#ifndef COMPANION_S3_I2S_AUDIO_BACKEND_H
#define COMPANION_S3_I2S_AUDIO_BACKEND_H

#include "audio_target_adapter.h"

#include "driver/i2s_std.h"

#include "esp_sr_voice_runtime.h"
#include <stdatomic.h>

/* Official Xiaozhi Opus uses 60 ms at 16 kHz: 960 decoded mono samples.
 * This is intentionally separate from the 512-sample ESP-SR input bound. */
#define COMPANION_S3_AUDIO_PLAYBACK_MAX_SAMPLES (960U)

typedef struct {
    i2s_chan_handle_t rx;
    i2s_chan_handle_t tx;
    i2s_std_config_t config;
    /* Even millisecond timestamp plus SDK success bit; init is not health. */
    atomic_uint_least32_t rx_health_event, tx_health_event;
} companion_s3_i2s_audio_backend_t;

/* The INMP441/MAX98357A wiring is still verification-only for the current
 * board profile.  Keep the release fact in this target-owned adapter so the
 * application cannot accidentally enable I2S GPIO/DMA before continuity,
 * voltage, clock and playback evidence is accepted.  A future HIL-backed
 * task may change this one fact; no runtime probe or optimistic default is
 * allowed. */
bool companion_s3_i2s_audio_backend_physical_binding_released(void);

bool companion_s3_i2s_audio_backend_init(companion_s3_i2s_audio_backend_t *backend);
const companion_s3_audio_target_ops_t *companion_s3_i2s_audio_backend_ops(void);

/* Reads one mono PCM inference frame from the reviewed RX channel. The
 * conversion is deliberately owned by this target adapter: ESP-SR receives
 * signed 16-bit samples regardless of the physical I2S slot width. */
bool companion_s3_i2s_audio_backend_read_pcm(void *context, int16_t *pcm, size_t requested_samples,
                                             size_t *received_samples);

bool companion_s3_i2s_audio_backend_write_pcm(void *context, const int16_t *pcm, size_t samples);

#endif
