#ifndef COMPANION_COTA_STORAGE_WITNESS_H
#define COMPANION_COTA_STORAGE_WITNESS_H

#include "cota_nvs_preserve.h"
#include <stddef.h>

typedef struct {
    const char *name;
    uint32_t address, bytes;
    uint8_t md5[16], sha256[32];
} companion_cota_storage_range_t;

typedef enum {
    COMPANION_COTA_STORAGE_DISABLED = 0,
    COMPANION_COTA_STORAGE_READY,
    COMPANION_COTA_STORAGE_GATE_REJECTED,
    COMPANION_COTA_STORAGE_SECURITY_REJECTED,
    COMPANION_COTA_STORAGE_GEOMETRY_REJECTED,
    COMPANION_COTA_STORAGE_READ_REJECTED,
    COMPANION_COTA_STORAGE_UNSTABLE
} companion_cota_storage_result_t;

typedef struct {
    companion_cota_storage_result_t result;
    unsigned ranges;
    uint32_t covered_bytes;
} companion_cota_storage_status_t;

typedef void (*companion_cota_storage_emit_t)(const companion_cota_storage_range_t *, void *);

/* Startup-only, before product services. Fixed 16 MiB layout, two independent
 * raw reads per range; key bytes/fingerprints are never emitted. Read-only key
 * equality/CRC/tail validation must already have passed with zero writes. */
companion_cota_storage_status_t
companion_cota_storage_witness_run(const companion_cota_nvs_preserve_status_t *keys,
                                   companion_cota_storage_emit_t emit, void *context);

#endif
