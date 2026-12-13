#ifndef COTA_DEPLOYMENT_EFUSE_STUB_H
#define COTA_DEPLOYMENT_EFUSE_STUB_H
#include "nvs.h"
#define SOC_EFUSE_SECURE_BOOT_KEY_DIGESTS 3U
typedef enum {
    EFUSE_BLK_KEY0 = 4,
    EFUSE_BLK_KEY1,
    EFUSE_BLK_KEY2,
    EFUSE_BLK_KEY3,
    EFUSE_BLK_KEY4,
    EFUSE_BLK_KEY5,
    EFUSE_BLK_KEY_MAX
} esp_efuse_block_t;
typedef enum {
    ESP_EFUSE_KEY_PURPOSE_HMAC_UP = 8,
    ESP_EFUSE_KEY_PURPOSE_SECURE_BOOT_DIGEST0 = 9,
    ESP_EFUSE_KEY_PURPOSE_SECURE_BOOT_DIGEST1,
    ESP_EFUSE_KEY_PURPOSE_SECURE_BOOT_DIGEST2
} esp_efuse_purpose_t;
typedef struct {
    const void *key_digests[SOC_EFUSE_SECURE_BOOT_KEY_DIGESTS];
} esp_secure_boot_key_digests_t;
esp_err_t esp_secure_boot_read_key_digests(esp_secure_boot_key_digests_t *roots);
bool esp_efuse_get_digest_revoke(unsigned slot);
bool esp_efuse_find_purpose(esp_efuse_purpose_t purpose, esp_efuse_block_t *block);
esp_efuse_purpose_t esp_efuse_get_key_purpose(esp_efuse_block_t block);
bool esp_efuse_get_key_dis_read(esp_efuse_block_t block);
esp_err_t esp_efuse_read_block(esp_efuse_block_t block, void *out, size_t offset_bits,
                               size_t size_bits);
#endif
