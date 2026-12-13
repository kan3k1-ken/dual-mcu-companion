#ifndef COMPANION_U5_OTA_ROLLBACK_COUNTER_H
#define COMPANION_U5_OTA_ROLLBACK_COUNTER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_U5_OTA_ROLLBACK_RECORD_BYTES 16U

typedef struct {
    uint32_t counter;
    uint32_t generation;
    uint8_t slot;
    bool initialized;
} companion_u5_ota_rollback_counter_t;

typedef struct {
    void *context;
    bool (*read)(void *context, uint8_t slot, uint8_t *record, size_t size);
    bool (*erase)(void *context, uint8_t slot);
    bool (*program)(void *context, uint8_t slot, const uint8_t *record, size_t size);
} companion_u5_ota_rollback_storage_t;

bool companion_u5_ota_rollback_record_encode(uint32_t counter, uint32_t generation, uint8_t *record,
                                             size_t size);
bool companion_u5_ota_rollback_record_decode(const uint8_t *record, size_t size, uint32_t *counter,
                                             uint32_t *generation);
bool companion_u5_ota_rollback_counter_select(const uint8_t *slot0, const uint8_t *slot1,
                                              companion_u5_ota_rollback_counter_t *selected);
bool companion_u5_ota_rollback_counter_accepts(const companion_u5_ota_rollback_counter_t *selected,
                                               uint32_t candidate);
/* Strict admission for a new normal release. The bootloader trial path keeps
 * using accepts(), which intentionally permits equality for rollback. */
bool companion_u5_ota_rollback_counter_admits(const companion_u5_ota_rollback_counter_t *selected,
                                              uint32_t candidate);
bool companion_u5_ota_rollback_counter_load(const companion_u5_ota_rollback_storage_t *storage,
                                            companion_u5_ota_rollback_counter_t *selected);
bool companion_u5_ota_rollback_counter_update(const companion_u5_ota_rollback_storage_t *storage,
                                              uint32_t candidate,
                                              companion_u5_ota_rollback_counter_t *selected);

#endif
