#ifndef COTA_SNAPSHOT_TEST_SDK_H
#define COTA_SNAPSHOT_TEST_SDK_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
typedef int esp_err_t;
typedef struct esp_flash_t esp_flash_t;
enum { ESP_OK = 0, ESP_FAIL = -1, ESP_MAC_BASE = 0 };
typedef struct { uint32_t secure_version; char version[32]; } esp_app_desc_t;
esp_err_t esp_flash_get_size(esp_flash_t *, uint32_t *);
esp_err_t esp_flash_read(esp_flash_t *, void *, uint32_t, uint32_t);
bool esp_ptr_internal(const void *);
bool esp_secure_boot_enabled(void);
bool esp_flash_encryption_enabled(void);
void vTaskDelay(unsigned);
void bootloader_random_enable(void);
void bootloader_random_disable(void);
void esp_fill_random(void *, size_t);
const esp_app_desc_t *esp_app_get_description(void);
esp_err_t esp_read_mac(uint8_t *, int);
#endif
