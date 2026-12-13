#ifndef COTA_TRIAL_FLASH_ENCRYPT_STUB_H
#define COTA_TRIAL_FLASH_ENCRYPT_STUB_H
#include <stdbool.h>
enum { ESP_FLASH_ENC_MODE_DISABLED = 0, ESP_FLASH_ENC_MODE_RELEASE = 1 };
bool esp_flash_encryption_enabled(void);
int esp_get_flash_encryption_mode(void);
#endif
