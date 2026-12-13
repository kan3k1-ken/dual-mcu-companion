#ifndef COMPANION_U5_W25Q128_TARGET_BACKEND_H
#define COMPANION_U5_W25Q128_TARGET_BACKEND_H
#include "u5_fault_log_storage.h"
#include <stdbool.h>
#include <stdint.h>
#define COMPANION_U5_W25Q128_FAULT_LOG_ADDRESS                                                     \
    (COMPANION_U5_W25Q128_CAPACITY_BYTES - COMPANION_U5_W25Q128_SECTOR_BYTES)
typedef struct {
    companion_u5_fault_log_storage_t storage;
    uint8_t jedec_id[3];
    bool initialized;
} companion_u5_w25q128_target_backend_t;
bool companion_u5_w25q128_target_backend_init(companion_u5_w25q128_target_backend_t *backend);
const companion_u5_fault_log_storage_t *
companion_u5_w25q128_target_backend_storage(const companion_u5_w25q128_target_backend_t *backend);
#endif
