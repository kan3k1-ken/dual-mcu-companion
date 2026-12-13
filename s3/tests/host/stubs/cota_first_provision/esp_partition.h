#ifndef COTA_FIRST_PROVISION_PARTITION_STUB_H
#define COTA_FIRST_PROVISION_PARTITION_STUB_H
#include "nvs.h"
#include <stdbool.h>
typedef struct {
    unsigned type;
    uint32_t address, size;
    bool encrypted;
} esp_partition_t;
enum {
    ESP_PARTITION_TYPE_APP = 0,
    ESP_PARTITION_TYPE_DATA = 1,
    ESP_PARTITION_SUBTYPE_DATA_NVS_KEYS = 4
};
const esp_partition_t *esp_partition_find_first(unsigned type, unsigned subtype, const char *label);
#endif
