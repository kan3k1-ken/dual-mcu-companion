#ifndef COTA_STORAGE_TEST_SDK_H
#define COTA_STORAGE_TEST_SDK_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
typedef int esp_err_t;
typedef struct esp_flash_t esp_flash_t;
enum { ESP_OK = 0, ESP_FAIL = -1 };
typedef struct {
    void *handle;
} mbedtls_md5_context;
typedef struct {
    void *handle;
} mbedtls_sha256_context;
esp_err_t esp_flash_get_size(esp_flash_t *, uint32_t *);
esp_err_t esp_flash_read(esp_flash_t *, void *, uint32_t, uint32_t);
bool esp_ptr_internal(const void *);
bool esp_secure_boot_enabled(void);
bool esp_flash_encryption_enabled(void);
void vTaskDelay(unsigned);
void mbedtls_md5_init(mbedtls_md5_context *);
void mbedtls_md5_free(mbedtls_md5_context *);
int mbedtls_md5_starts(mbedtls_md5_context *);
int mbedtls_md5_update(mbedtls_md5_context *, const uint8_t *, size_t);
int mbedtls_md5_finish(mbedtls_md5_context *, uint8_t *);
void mbedtls_sha256_init(mbedtls_sha256_context *);
void mbedtls_sha256_free(mbedtls_sha256_context *);
int mbedtls_sha256_starts(mbedtls_sha256_context *, int);
int mbedtls_sha256_update(mbedtls_sha256_context *, const uint8_t *, size_t);
int mbedtls_sha256_finish(mbedtls_sha256_context *, uint8_t *);
#endif
