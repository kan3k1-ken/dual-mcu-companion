#ifndef COMPANION_S3_XIAOZHI_ACTIVATION_SYSTEM_INFO_H
#define COMPANION_S3_XIAOZHI_ACTIVATION_SYSTEM_INFO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_S3_XIAOZHI_SYSTEM_INFO_JSON_MAX 768U

typedef struct {
    uint32_t flash_size_bytes;
    uint32_t psram_size_bytes;
    uint32_t minimum_free_heap_bytes;
    const char *mac_address;
    const char *uuid;
    const char *chip_model_name;
    uint32_t chip_model;
    uint32_t chip_cores;
    uint32_t chip_revision;
    uint32_t chip_features;
    const char *application_name;
    const char *application_version;
    const char *application_compile_time;
    const char *idf_version;
    const char *application_elf_sha256;
} companion_s3_xiaozhi_system_info_t;

/* Builds the documented official Xiaozhi OTA system-information JSON body. */
bool companion_s3_xiaozhi_system_info_build(const companion_s3_xiaozhi_system_info_t *info,
                                            char *json, size_t json_capacity, size_t *json_bytes);

#endif
