#ifndef COMPANION_S3_COTA_RUNTIME_HEALTH_H
#define COMPANION_S3_COTA_RUNTIME_HEALTH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_S3_COTA_HEALTH_RECORD_BYTES 120U
#define COMPANION_S3_COTA_LOCAL_HEALTH_FRESH_MS 2000U

enum {
    COMPANION_S3_COTA_LOCAL_HEALTH_RUNTIME = 1U << 0,
    COMPANION_S3_COTA_LOCAL_HEALTH_STORAGE = 1U << 1,
    COMPANION_S3_COTA_LOCAL_HEALTH_LINK = 1U << 2,
    COMPANION_S3_COTA_LOCAL_HEALTH_WIFI = 1U << 3,
    COMPANION_S3_COTA_LOCAL_HEALTH_CAMERA = 1U << 4,
    COMPANION_S3_COTA_LOCAL_HEALTH_AUDIO_RX = 1U << 5,
    COMPANION_S3_COTA_LOCAL_HEALTH_AUDIO_TX = 1U << 6,
    COMPANION_S3_COTA_LOCAL_HEALTH_BLE = 1U << 7,
    COMPANION_S3_COTA_LOCAL_HEALTH_MEDIA = COMPANION_S3_COTA_LOCAL_HEALTH_CAMERA |
                                           COMPANION_S3_COTA_LOCAL_HEALTH_AUDIO_RX |
                                           COMPANION_S3_COTA_LOCAL_HEALTH_AUDIO_TX,
    COMPANION_S3_COTA_LOCAL_HEALTH_REQUIRED = 0x0fU,
    COMPANION_S3_COTA_LOCAL_HEALTH_ALL = 0xffU
};

typedef struct {
    uint32_t transaction;
    uint8_t source_sha256[32], package_sha256[32], manifest_sha256[32];
} companion_s3_cota_health_identity_t;

typedef struct {
    companion_s3_cota_health_identity_t identity;
    uint32_t required_mask, generation;
    uint8_t slot;
    bool present;
} companion_s3_cota_health_baseline_t;

typedef bool (*companion_s3_cota_health_read_fn)(void *context, uint8_t slot, uint8_t *wire,
                                                 size_t bytes);
typedef bool (*companion_s3_cota_health_write_fn)(void *context, uint8_t slot, const uint8_t *wire,
                                                  size_t bytes);
typedef bool (*companion_s3_cota_health_sync_fn)(void *context, uint8_t slot);
typedef struct {
    void *context;
    companion_s3_cota_health_read_fn read;
    companion_s3_cota_health_write_fn write;
    companion_s3_cota_health_sync_fn sync;
} companion_s3_cota_health_backend_t;

typedef struct {
    companion_s3_cota_health_backend_t backend;
    companion_s3_cota_health_baseline_t baseline;
    uint32_t available_mask, healthy_mask, observed_ms;
    bool initialized, observed, faulted;
} companion_s3_cota_runtime_health_t;

/* Immutable per-transaction expectation, not persisted health. Reset loads
 * requirements but never resurrects a successful source observation. CRC is
 * corruption detection; the target backend separately requires protected NVS. */
bool companion_s3_cota_health_baseline_encode(const companion_s3_cota_health_baseline_t *baseline,
                                              uint8_t wire[COMPANION_S3_COTA_HEALTH_RECORD_BYTES]);
bool companion_s3_cota_health_baseline_decode(
    const uint8_t wire[COMPANION_S3_COTA_HEALTH_RECORD_BYTES],
    companion_s3_cota_health_baseline_t *baseline);
bool companion_s3_cota_runtime_health_init(companion_s3_cota_runtime_health_t *owner,
                                           const companion_s3_cota_health_backend_t *backend);
/* Serialized collector provides real operation/status observations, not init
 * flags or client data. Invalid input explicitly revokes previous health. */
bool companion_s3_cota_runtime_health_observe(companion_s3_cota_runtime_health_t *owner,
                                              uint32_t available_mask, uint32_t healthy_mask,
                                              uint32_t now_ms);
/* SHB1 records from older receivers can also include on-demand media. */
uint32_t companion_s3_cota_ota_required_mask(uint32_t mask);
bool companion_s3_cota_runtime_health_bind_source(
    companion_s3_cota_runtime_health_t *owner, const companion_s3_cota_health_identity_t *identity,
    bool exact_source_verified, uint32_t now_ms);
bool companion_s3_cota_runtime_health_bound(const companion_s3_cota_runtime_health_t *owner,
                                            const companion_s3_cota_health_identity_t *identity);
bool companion_s3_cota_runtime_health_healthy(const companion_s3_cota_runtime_health_t *owner,
                                              const companion_s3_cota_health_identity_t *identity,
                                              uint32_t now_ms);

#endif
