#ifndef COMPANION_COTA_NVS_PRESERVE_H
#define COMPANION_COTA_NVS_PRESERVE_H

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    COMPANION_COTA_NVS_DISABLED = 0,
    COMPANION_COTA_NVS_READY,
    COMPANION_COTA_NVS_SECURITY_REJECTED,
    COMPANION_COTA_NVS_SOURCE_REJECTED,
    COMPANION_COTA_NVS_KEY_REJECTED,
    COMPANION_COTA_NVS_STORAGE_REJECTED,
    COMPANION_COTA_NVS_CONFLICT_REJECTED,
    COMPANION_COTA_NVS_WRITE_UNCERTAIN,
    COMPANION_COTA_NVS_CHANGED
} companion_cota_nvs_preserve_result_t;

typedef struct {
    companion_cota_nvs_preserve_result_t result;
    uint32_t source_counter;
    unsigned writes;
    bool nvs_unchanged;
} companion_cota_nvs_preserve_status_t;

/* Explicit pre-security maintenance only, once before all product/NVS services.
 * Reads/derives existing HMAC KEY0. Programs only a compatible nvs_keys record;
 * never generates keys, erases partitions, mounts/modifies NVS or writes eFuses.
 * Conflicting bits/records fail closed. Identical partial writes can resume.
 * Public status only: no key bytes or fingerprints are returned. */
companion_cota_nvs_preserve_status_t companion_cota_nvs_preserve_run(void);

#endif
