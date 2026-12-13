#ifndef COTA_FIRST_PROVISION_NVS_FLASH_STUB_H
#define COTA_FIRST_PROVISION_NVS_FLASH_STUB_H
#include "esp_partition.h"
typedef struct {
    uint8_t keys[64];
} nvs_sec_cfg_t;
esp_err_t nvs_flash_read_security_cfg(const esp_partition_t *part, nvs_sec_cfg_t *cfg);
esp_err_t nvs_flash_secure_init(nvs_sec_cfg_t *cfg);
#endif
