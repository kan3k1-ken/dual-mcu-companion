#include "xiaozhi_wake_audio_cache.h"

#include <string.h>

static size_t oldest_position(const companion_s3_xiaozhi_wake_audio_cache_t *cache) {
    return (cache->write_position + cache->capacity - cache->size) % cache->capacity;
}

bool companion_s3_xiaozhi_wake_audio_cache_init(companion_s3_xiaozhi_wake_audio_cache_t *cache,
                                                int16_t *storage, size_t storage_samples) {
    if (cache == NULL || storage == NULL || storage_samples == 0U) {
        return false;
    }
    *cache = (companion_s3_xiaozhi_wake_audio_cache_t){
        .storage = storage,
        .capacity = storage_samples,
        .initialized = true,
    };
    return true;
}

bool companion_s3_xiaozhi_wake_audio_cache_store(companion_s3_xiaozhi_wake_audio_cache_t *cache,
                                                 const int16_t *data, size_t samples) {
    size_t first;

    if (cache == NULL || !cache->initialized || cache->storage == NULL || data == NULL ||
        samples == 0U || cache->capacity == 0U) {
        return false;
    }
    if (samples >= cache->capacity) {
        (void)memcpy(cache->storage, &data[samples - cache->capacity],
                     cache->capacity * sizeof(cache->storage[0]));
        cache->size = cache->capacity;
        cache->write_position = 0U;
        return true;
    }

    first = cache->capacity - cache->write_position;
    if (samples <= first) {
        (void)memcpy(&cache->storage[cache->write_position], data,
                     samples * sizeof(cache->storage[0]));
    } else {
        (void)memcpy(&cache->storage[cache->write_position], data,
                     first * sizeof(cache->storage[0]));
        (void)memcpy(cache->storage, &data[first], (samples - first) * sizeof(cache->storage[0]));
    }
    cache->write_position = (cache->write_position + samples) % cache->capacity;
    cache->size = cache->size + samples > cache->capacity ? cache->capacity : cache->size + samples;
    return true;
}

size_t
companion_s3_xiaozhi_wake_audio_cache_read(const companion_s3_xiaozhi_wake_audio_cache_t *cache,
                                           size_t offset, int16_t *output, size_t samples) {
    size_t read_position;
    size_t first;

    if (cache == NULL || !cache->initialized || cache->storage == NULL || output == NULL ||
        samples == 0U || offset >= cache->size) {
        return 0U;
    }
    if (samples > cache->size - offset) {
        samples = cache->size - offset;
    }
    read_position = (oldest_position(cache) + offset) % cache->capacity;
    first = cache->capacity - read_position;
    if (samples <= first) {
        (void)memcpy(output, &cache->storage[read_position], samples * sizeof(output[0]));
    } else {
        (void)memcpy(output, &cache->storage[read_position], first * sizeof(output[0]));
        (void)memcpy(&output[first], cache->storage, (samples - first) * sizeof(output[0]));
    }
    return samples;
}

size_t
companion_s3_xiaozhi_wake_audio_cache_size(const companion_s3_xiaozhi_wake_audio_cache_t *cache) {
    return cache != NULL && cache->initialized ? cache->size : 0U;
}

void companion_s3_xiaozhi_wake_audio_cache_clear(companion_s3_xiaozhi_wake_audio_cache_t *cache) {
    if (cache != NULL && cache->initialized) {
        cache->size = 0U;
        cache->write_position = 0U;
    }
}
