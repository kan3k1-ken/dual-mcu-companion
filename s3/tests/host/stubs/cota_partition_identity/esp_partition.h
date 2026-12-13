#ifndef COMPANION_COTA_IDENTITY_ESP_PARTITION_STUB_H
#define COMPANION_COTA_IDENTITY_ESP_PARTITION_STUB_H

#include <stddef.h>
#include <stdint.h>

typedef int esp_err_t;
#define ESP_OK 0
#define ESP_FAIL (-1)
#define ESP_PARTITION_TYPE_APP 0U
#define ESP_PARTITION_TYPE_DATA 1U
#define ESP_PARTITION_SUBTYPE_APP_OTA_0 16U
#define ESP_PARTITION_SUBTYPE_APP_OTA_1 17U

typedef struct {
    uint32_t address;
    uint32_t size;
    uint8_t type;
    uint8_t subtype;
} esp_partition_t;

esp_err_t esp_partition_read(const esp_partition_t *partition, size_t offset, void *out,
                             size_t bytes);

#endif
