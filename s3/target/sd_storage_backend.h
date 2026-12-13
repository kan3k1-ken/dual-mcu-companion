#ifndef COMPANION_S3_SD_STORAGE_BACKEND_H
#define COMPANION_S3_SD_STORAGE_BACKEND_H

#include "storage_target_adapter.h"

#include "driver/gpio.h"
#include "driver/sdmmc_types.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#define COMPANION_S3_SD_BASE_PATH "/sdcard"
#define COMPANION_S3_SD_PATH_BYTES (COMPANION_S3_STORAGE_MAX_PATH_BYTES + 16U)
#define COMPANION_S3_SD_IO_BUFFER_BYTES 512U
#define COMPANION_S3_SD_MANIFEST_PATH "/config/model-manifest.json"
#define COMPANION_S3_SD_ACTIVATION_PATH "/config/model-activation.json"

typedef struct {
    bool fat32_verified;
    uint32_t measured_supply_mv;
} companion_s3_sd_storage_backend_config_t;

typedef struct {
    companion_s3_sd_storage_backend_config_t config;
    sdmmc_card_t *card;
    FILE *pending_file;
    char final_path[COMPANION_S3_SD_PATH_BYTES];
    char pending_path[COMPANION_S3_SD_PATH_BYTES];
    uint8_t expected_sha256[COMPANION_S3_STORAGE_SHA256_BYTES];
    uint32_t expected_bytes;
    uint32_t written_bytes;
    bool mounted;
    bool spi_bus_initialized;
} companion_s3_sd_storage_backend_t;

void companion_s3_sd_storage_backend_init(companion_s3_sd_storage_backend_t *backend,
                                          const companion_s3_sd_storage_backend_config_t *config);

bool companion_s3_sd_storage_backend_set_verified_facts(companion_s3_sd_storage_backend_t *backend,
                                                        bool fat32_verified,
                                                        uint32_t measured_supply_mv);

bool companion_s3_sd_storage_backend_read_mount_facts(void *context,
                                                      companion_s3_storage_mount_facts_t *facts);
bool companion_s3_sd_storage_backend_begin_write(
    void *context, const char *path, size_t path_capacity,
    const companion_s3_storage_write_manifest_t *manifest);
bool companion_s3_sd_storage_backend_write_chunk(void *context, const uint8_t *data, size_t length);
bool companion_s3_sd_storage_backend_commit_write(void *context,
                                                  companion_s3_storage_commit_evidence_t *evidence);
bool companion_s3_sd_storage_backend_abort_write(void *context);
bool companion_s3_sd_storage_backend_recover(void *context);

/* Reads one committed file into a caller-owned bounded buffer. The file must
 * be on an allowed storage class and the backend must already be mounted. */
bool companion_s3_sd_storage_backend_read_committed(void *context, const char *path,
                                                    size_t path_capacity, uint8_t *buffer,
                                                    size_t buffer_capacity, size_t *bytes_read);

/* Streams one committed file through SHA-256 without allocating a file-sized
 * buffer. This is evidence collection only; it does not activate a model. */
bool companion_s3_sd_storage_backend_hash_committed(
    void *context, const char *path, size_t path_capacity, uint32_t max_bytes,
    uint8_t digest[COMPANION_S3_STORAGE_SHA256_BYTES], uint32_t *bytes_read);

#endif
