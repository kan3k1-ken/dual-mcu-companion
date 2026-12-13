#ifndef COMPANION_S3_LOCAL_MODEL_SD_BACKEND_H
#define COMPANION_S3_LOCAL_MODEL_SD_BACKEND_H

#include "local_model_manifest_parser.h"
#include "local_model_target_backend.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* `s3/partitions.csv`: the 0x400000 internal `model` partition is reserved
 * for ESP-SR WakeNet/MultiNet assets. It is not a local-language-model
 * capacity because language assets are verified from microSD. */
#define COMPANION_S3_N16R8_ESP_SR_MODEL_PARTITION_BYTES (0x400000U)

typedef bool (*companion_s3_local_model_sd_read_file_fn)(void *context, const char *path,
                                                         size_t path_capacity, uint8_t *buffer,
                                                         size_t buffer_capacity,
                                                         size_t *bytes_read);
typedef bool (*companion_s3_local_model_sd_hash_file_fn)(
    void *context, const char *path, size_t path_capacity, uint32_t max_bytes,
    uint8_t digest[COMPANION_S3_MODEL_SHA256_BYTES], uint32_t *bytes_read);

typedef struct {
    void *context;
    companion_s3_local_model_sd_read_file_fn read_file;
    companion_s3_local_model_sd_hash_file_fn hash_file;
    const char *manifest_path;
    const char *activation_path;
    uint32_t model_asset_max_bytes;
} companion_s3_local_model_sd_backend_config_t;

typedef struct {
    companion_s3_local_model_sd_backend_config_t config;
    uint8_t manifest_json[COMPANION_S3_MODEL_MANIFEST_MAX_JSON_BYTES];
    uint8_t activation_json[COMPANION_S3_MODEL_ACTIVATION_MAX_JSON_BYTES];
} companion_s3_local_model_sd_backend_t;

bool companion_s3_local_model_sd_backend_init(
    companion_s3_local_model_sd_backend_t *backend,
    const companion_s3_local_model_sd_backend_config_t *config);

bool companion_s3_local_model_sd_backend_read_manifest(void *context,
                                                       companion_s3_model_manifest_t *manifest);
bool companion_s3_local_model_sd_backend_read_activation_evidence(
    void *context, const companion_s3_model_manifest_t *manifest,
    companion_s3_model_activation_evidence_t *evidence);

companion_s3_local_model_target_backend_config_t
companion_s3_local_model_sd_backend_target_config(companion_s3_local_model_sd_backend_t *backend);

#endif
