#include "audio_hil_playback_probe.h"

#include <stdint.h>

static const int16_t k_cycle[32U] = {
    0,      2296,   4592,   6755,   8485,   10176,  11087, 11778, 12000, 11778, 11087,
    10176,  8485,   6755,   4592,   2296,   0,      -2296, -4592, -6755, -8485, -10176,
    -11087, -11778, -12000, -11778, -11087, -10176, -8485, -6755, -4592, -2296,
};

bool companion_s3_audio_hil_playback_probe_fill(int16_t *samples, size_t capacity,
                                                size_t *written) {
    if (samples == NULL || written == NULL || capacity < COMPANION_S3_AUDIO_HIL_PLAYBACK_SAMPLES) {
        return false;
    }
    for (size_t index = 0U; index < COMPANION_S3_AUDIO_HIL_PLAYBACK_SAMPLES; ++index) {
        samples[index] = k_cycle[index % (sizeof(k_cycle) / sizeof(k_cycle[0]))];
    }
    *written = COMPANION_S3_AUDIO_HIL_PLAYBACK_SAMPLES;
    return true;
}

bool companion_s3_audio_hil_pcm_summary_add(companion_s3_audio_hil_pcm_summary_t *summary,
                                            const int16_t *samples, size_t count) {
    if (summary == NULL || samples == NULL || count == 0U || count > SIZE_MAX - summary->samples) {
        return false;
    }
    for (size_t index = 0U; index < count; ++index) {
        const int32_t sample = samples[index];
        const int32_t magnitude = sample < 0 ? -sample : sample;

        if (magnitude > summary->peak) {
            summary->peak = magnitude;
        }
        if (sample != 0) {
            ++summary->nonzero;
        }
    }
    summary->samples += count;
    return true;
}
