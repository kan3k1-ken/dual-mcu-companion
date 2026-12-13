#include "u5_tof_sample_cache.h"

#include <stddef.h>

void companion_u5_tof_sample_cache_update(companion_u5_tof_sample_cache_t *cache, bool valid,
                                          uint16_t distance_mm, uint32_t measured_at_ms) {
    if (cache == NULL)
        return;
    if (!valid) {
        companion_u5_tof_sample_cache_invalidate(cache);
        return;
    }
    cache->distance_mm = distance_mm;
    cache->measured_at_ms = measured_at_ms;
    cache->valid = true;
}

bool companion_u5_tof_sample_cache_project(const companion_u5_tof_sample_cache_t *cache,
                                           uint32_t now_ms, uint32_t max_age_ms,
                                           uint16_t *distance_mm) {
    if (cache == NULL || distance_mm == NULL || !cache->valid || max_age_ms == 0U ||
        (uint32_t)(now_ms - cache->measured_at_ms) > max_age_ms) {
        return false;
    }
    *distance_mm = cache->distance_mm;
    return true;
}

void companion_u5_tof_sample_cache_invalidate(companion_u5_tof_sample_cache_t *cache) {
    if (cache == NULL)
        return;
    *cache = (companion_u5_tof_sample_cache_t){0};
}
