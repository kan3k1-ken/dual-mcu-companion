#ifndef COMPANION_U5_TOF_SAMPLE_CACHE_H
#define COMPANION_U5_TOF_SAMPLE_CACHE_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint16_t distance_mm;
    uint32_t measured_at_ms;
    bool valid;
} companion_u5_tof_sample_cache_t;

void companion_u5_tof_sample_cache_update(companion_u5_tof_sample_cache_t *cache, bool valid,
                                          uint16_t distance_mm, uint32_t measured_at_ms);
bool companion_u5_tof_sample_cache_project(const companion_u5_tof_sample_cache_t *cache,
                                           uint32_t now_ms, uint32_t max_age_ms,
                                           uint16_t *distance_mm);
void companion_u5_tof_sample_cache_invalidate(companion_u5_tof_sample_cache_t *cache);

#endif
