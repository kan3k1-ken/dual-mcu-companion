#ifndef COMPANION_U5_FLASH_MAP_BACKEND_H
#define COMPANION_U5_FLASH_MAP_BACKEND_H

#include <storage/flash_map.h>

#define FLASH_DEVICE_ID 0

static inline uint32_t flash_area_get_off(const struct flash_area *area) { return area->fa_off; }
static inline uint32_t flash_area_get_size(const struct flash_area *area) { return area->fa_size; }
static inline uint32_t flash_sector_get_off(const struct flash_sector *sector) { return sector->fs_off; }
static inline uint32_t flash_sector_get_size(const struct flash_sector *sector) { return sector->fs_size; }
static inline uint8_t flash_area_get_device_id(const struct flash_area *area) { return area->fa_device_id; }
static inline uint8_t flash_area_get_id(const struct flash_area *area) { return area->fa_id; }

#endif
