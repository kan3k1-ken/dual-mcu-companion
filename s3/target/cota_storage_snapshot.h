#ifndef COMPANION_COTA_STORAGE_SNAPSHOT_H
#define COMPANION_COTA_STORAGE_SNAPSHOT_H

#include "cota_storage_witness.h"

enum {
    COMPANION_COTA_SNAPSHOT_HEADER_BYTES = 192,
    COMPANION_COTA_SNAPSHOT_BLOCK_BYTES = 4096,
    COMPANION_COTA_SNAPSHOT_FRAME_BYTES = 16 + 4096 + 16
};

typedef enum {
    COMPANION_COTA_SNAPSHOT_DISABLED = 0,
    COMPANION_COTA_SNAPSHOT_READY,
    COMPANION_COTA_SNAPSHOT_GATE_REJECTED,
    COMPANION_COTA_SNAPSHOT_SECURITY_REJECTED,
    COMPANION_COTA_SNAPSHOT_GEOMETRY_REJECTED,
    COMPANION_COTA_SNAPSHOT_CRYPTO_REJECTED,
    COMPANION_COTA_SNAPSHOT_READ_REJECTED,
    COMPANION_COTA_SNAPSHOT_UNSTABLE,
    COMPANION_COTA_SNAPSHOT_TRANSPORT_REJECTED
} companion_cota_snapshot_result_t;

typedef struct {
    companion_cota_snapshot_result_t result;
    unsigned frames;
    uint32_t covered_bytes;
} companion_cota_snapshot_status_t;

/* The callback receives public header (true) or authenticated ciphertext
 * (false), never plaintext. A failed callback stops export permanently. */
typedef bool (*companion_cota_snapshot_emit_t)(bool header, const uint8_t *wire, size_t bytes,
                                               void *context);

/* Startup-only, after the existing zero-write key and storage witness gates.
 * Complete fixed 16 MiB, including keys, double-read before encrypting each
 * block. Entropy collection is disabled before any Flash/USB export. No Flash,
 * NVS, eFuse or product-service writes; no plaintext/hash output of key bytes. */
companion_cota_snapshot_status_t
companion_cota_storage_snapshot_run(const companion_cota_nvs_preserve_status_t *keys,
                                    const companion_cota_storage_status_t *storage,
                                    companion_cota_snapshot_emit_t emit, void *context);

#endif
