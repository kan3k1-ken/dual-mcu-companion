#ifndef COMPANION_S3_AUDIO_HIL_PLAYBACK_PROBE_H
#define COMPANION_S3_AUDIO_HIL_PLAYBACK_PROBE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_S3_AUDIO_HIL_PLAYBACK_SAMPLES 160U
#define COMPANION_S3_AUDIO_HIL_PLAYBACK_REPETITIONS 200U
#define COMPANION_S3_AUDIO_HIL_PLAYBACK_SAMPLE_RATE_HZ 16000U

/* The audible HIL sequence is intentionally formed from small blocks. This
 * avoids placing a two-second PCM buffer on the S3 task stack. */
#define COMPANION_S3_AUDIO_HIL_PLAYBACK_TOTAL_SAMPLES                                              \
    (COMPANION_S3_AUDIO_HIL_PLAYBACK_SAMPLES * COMPANION_S3_AUDIO_HIL_PLAYBACK_REPETITIONS)

typedef struct {
    size_t samples;
    size_t nonzero;
    int32_t peak;
} companion_s3_audio_hil_pcm_summary_t;

/* Generate five cycles of a bounded 1 kHz, 16 kHz PCM probe. The helper is
 * deterministic and hardware-independent so the HIL waveform cannot silently
 * become an unbounded or zero-filled buffer. */
bool companion_s3_audio_hil_playback_probe_fill(int16_t *samples, size_t capacity, size_t *written);

/* Aggregates bounded PCM frames for HIL-only acoustic-path evidence. */
bool companion_s3_audio_hil_pcm_summary_add(companion_s3_audio_hil_pcm_summary_t *summary,
                                            const int16_t *samples, size_t count);

#endif
