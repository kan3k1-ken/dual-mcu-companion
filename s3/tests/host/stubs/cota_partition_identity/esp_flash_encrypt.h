#ifndef COMPANION_COTA_IDENTITY_ESP_FLASH_ENCRYPT_STUB_H
#define COMPANION_COTA_IDENTITY_ESP_FLASH_ENCRYPT_STUB_H
#include <stdbool.h>
typedef enum {
    ESP_FLASH_ENC_MODE_DISABLED,
    ESP_FLASH_ENC_MODE_DEVELOPMENT,
    ESP_FLASH_ENC_MODE_RELEASE
} esp_flash_enc_mode_t;
bool esp_flash_encryption_enabled(void);
esp_flash_enc_mode_t esp_get_flash_encryption_mode(void);
#endif
