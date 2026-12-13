#ifndef COMPANION_COTA_IDENTITY_ESP_IMAGE_FORMAT_STUB_H
#define COMPANION_COTA_IDENTITY_ESP_IMAGE_FORMAT_STUB_H

#include "esp_partition.h"

#define ESP_IMAGE_HEADER_MAGIC 0xe9U
#define ESP_IMAGE_MAX_SEGMENTS 16U

typedef struct {
    uint32_t offset;
    uint32_t size;
} esp_partition_pos_t;

typedef struct {
    uint8_t magic;
    uint8_t segment_count;
    uint8_t hash_appended;
} esp_image_header_t;

typedef struct {
    uint32_t start_addr;
    esp_image_header_t image;
    uint32_t image_len;
    uint8_t image_digest[32];
} esp_image_metadata_t;

typedef enum { ESP_IMAGE_VERIFY, ESP_IMAGE_VERIFY_SILENT } esp_image_load_mode_t;

esp_err_t esp_image_verify(esp_image_load_mode_t mode, const esp_partition_pos_t *position,
                           esp_image_metadata_t *metadata);

#endif
