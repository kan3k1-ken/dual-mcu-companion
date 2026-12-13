#ifndef COTA_DEPLOYMENT_FLASH_ENCRYPT_STUB_H
#define COTA_DEPLOYMENT_FLASH_ENCRYPT_STUB_H
#include <stdbool.h>
enum { ESP_FLASH_ENC_MODE_DEVELOPMENT = 1, ESP_FLASH_ENC_MODE_RELEASE = 2 };
bool esp_flash_encryption_enabled(void);
int esp_get_flash_encryption_mode(void);
#endif
