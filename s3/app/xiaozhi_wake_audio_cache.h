#ifndef COMPANION_S3_XIAOZHI_WAKE_AUDIO_CACHE_H
#define COMPANION_S3_XIAOZHI_WAKE_AUDIO_CACHE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Pinned official Xiaozhi cache: two seconds of 16 kHz mono PCM. */
#define COMPANION_S3_XIAOZHI_WAKE_AUDIO_CACHE_SAMPLES (16000U * 2U)

typedef struct {
    int16_t *storage;
    size_t capacity;
    size_t size;
    size_t write_position;
    bool initialized;
} companion_s3_xiaozhi_wake_audio_cache_t;

/* The target supplies PSRAM storage; host tests supply fixed storage. */
bool companion_s3_xiaozhi_wake_audio_cache_init(companion_s3_xiaozhi_wake_audio_cache_t *cache,
                                                int16_t *storage, size_t storage_samples);

/* Stores PCM in temporal order and retains only the newest capacity samples. */
bool companion_s3_xiaozhi_wake_audio_cache_store(companion_s3_xiaozhi_wake_audio_cache_t *cache,
                                                 const int16_t *data, size_t samples);

/* Reads samples from oldest to newest, matching WakeWordAudioCache::Read. */
size_t
companion_s3_xiaozhi_wake_audio_cache_read(const companion_s3_xiaozhi_wake_audio_cache_t *cache,
                                           size_t offset, int16_t *output, size_t samples);

size_t
companion_s3_xiaozhi_wake_audio_cache_size(const companion_s3_xiaozhi_wake_audio_cache_t *cache);

void companion_s3_xiaozhi_wake_audio_cache_clear(companion_s3_xiaozhi_wake_audio_cache_t *cache);

#endif
