#ifndef COTA_DEPLOYMENT_PARTITION_STUB_H
#define COTA_DEPLOYMENT_PARTITION_STUB_H
#include "nvs.h"
#include <stdbool.h>
typedef struct {
    unsigned type;
    uint32_t address, size;
    bool encrypted;
} esp_partition_t;
enum {
    ESP_PARTITION_TYPE_DATA = 1,
    ESP_PARTITION_SUBTYPE_DATA_NVS_KEYS = 4,
    ESP_PARTITION_MMAP_DATA = 0
};
typedef uint32_t esp_partition_mmap_handle_t;
const esp_partition_t *esp_partition_find_first(unsigned type, unsigned subtype, const char *label);
esp_err_t esp_partition_mmap(const esp_partition_t *part, size_t offset, size_t size, int memory,
                             const void **out, esp_partition_mmap_handle_t *handle);
void esp_partition_munmap(esp_partition_mmap_handle_t handle);
#endif
