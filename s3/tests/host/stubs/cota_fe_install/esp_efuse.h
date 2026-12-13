#ifndef COTA_FE_TEST_EFUSE_H
#define COTA_FE_TEST_EFUSE_H
#include "test_sdk.h"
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
    ESP_EFUSE_KEY_PURPOSE_USER,
    ESP_EFUSE_KEY_PURPOSE_XTS_AES_256_KEY_1 = 2,
    ESP_EFUSE_KEY_PURPOSE_XTS_AES_256_KEY_2,
    ESP_EFUSE_KEY_PURPOSE_XTS_AES_128_KEY,
    ESP_EFUSE_KEY_PURPOSE_HMAC_UP = 8
} esp_efuse_purpose_t;
typedef struct esp_efuse_desc_t esp_efuse_desc_t;
extern const esp_efuse_desc_t *ESP_EFUSE_SPI_BOOT_CRYPT_CNT[];
esp_err_t esp_efuse_read_field_cnt(const esp_efuse_desc_t *[], size_t *);
esp_efuse_purpose_t esp_efuse_get_key_purpose(esp_efuse_block_t);
bool esp_efuse_get_key_dis_read(esp_efuse_block_t);
bool esp_efuse_get_key_dis_write(esp_efuse_block_t);
bool esp_efuse_get_keypurpose_dis_write(esp_efuse_block_t);
bool esp_efuse_key_block_unused(esp_efuse_block_t);
esp_err_t esp_efuse_write_key(esp_efuse_block_t, esp_efuse_purpose_t, const void *, size_t);
#endif
