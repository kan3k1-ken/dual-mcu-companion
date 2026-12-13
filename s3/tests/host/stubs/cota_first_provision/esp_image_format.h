#ifndef COTA_FIRST_PROVISION_IMAGE_STUB_H
#define COTA_FIRST_PROVISION_IMAGE_STUB_H
#include "esp_partition.h"
typedef struct {
    uint32_t offset, size;
} esp_partition_pos_t;
typedef struct {
    uint32_t image_len;
} esp_image_metadata_t;
enum { ESP_IMAGE_VERIFY_SILENT = 1 };
esp_err_t esp_image_verify(int mode, const esp_partition_pos_t *pos,
                           esp_image_metadata_t *metadata);
#endif
