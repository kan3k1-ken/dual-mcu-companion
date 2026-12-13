#ifndef COTA_FIRST_PROVISION_OTA_STUB_H
#define COTA_FIRST_PROVISION_OTA_STUB_H
#include "esp_partition.h"
#define ESP_APP_DESC_MAGIC_WORD UINT32_C(0xabcd5432)
typedef struct {
    uint32_t magic_word, secure_version;
    char version[32];
} esp_app_desc_t;
typedef enum {
    ESP_OTA_IMG_VALID = 2,
    ESP_OTA_IMG_UNDEFINED = -1,
    ESP_OTA_IMG_PENDING_VERIFY = 1
} esp_ota_img_states_t;
const esp_partition_t *esp_ota_get_running_partition(void);
const esp_partition_t *esp_ota_get_boot_partition(void);
esp_err_t esp_ota_get_partition_description(const esp_partition_t *part, esp_app_desc_t *desc);
esp_err_t esp_ota_get_state_partition(const esp_partition_t *part, esp_ota_img_states_t *state);
#endif
