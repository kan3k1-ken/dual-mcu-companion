#ifndef COTA_NVS_PRESERVE_TEST_SDK_H
#define COTA_NVS_PRESERVE_TEST_SDK_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
typedef int esp_err_t;
enum { ESP_OK = 0, ESP_FAIL = -1, ESP_ERR_NVS_KEYS_NOT_INITIALIZED = -2 };
enum {
    ESP_PARTITION_TYPE_APP = 0,
    ESP_PARTITION_TYPE_DATA = 1,
    ESP_PARTITION_SUBTYPE_DATA_NVS = 2,
    ESP_PARTITION_SUBTYPE_DATA_NVS_KEYS = 4
};
typedef struct {
    unsigned type;
    uint32_t address, size;
    bool encrypted;
} esp_partition_t;
typedef struct {
    uint32_t magic_word, secure_version;
    char version[32];
} esp_app_desc_t;
#define ESP_APP_DESC_MAGIC_WORD UINT32_C(0xabcd5432)
typedef enum {
    ESP_OTA_IMG_VALID,
    ESP_OTA_IMG_UNDEFINED,
    ESP_OTA_IMG_PENDING_VERIFY
} esp_ota_img_states_t;
enum { EFUSE_BLK_KEY0, ESP_EFUSE_KEY_PURPOSE_HMAC_UP = 8, HMAC_KEY0 = 0, NVS_SEC_SCHEME_HMAC = 1 };
typedef struct {
    int hmac_key_id;
} nvs_sec_config_hmac_t;
#define NVS_KEY_SIZE 32
typedef struct {
    uint8_t eky[NVS_KEY_SIZE], tky[NVS_KEY_SIZE];
} nvs_sec_cfg_t;
typedef struct {
    int scheme_id;
    void *scheme_data;
} nvs_sec_scheme_t;
typedef struct {
    uint8_t data[16384];
    size_t used;
} mbedtls_sha256_context;
bool esp_ptr_internal(const void *p);
bool esp_secure_boot_enabled(void);
bool esp_flash_encryption_enabled(void);
int esp_efuse_get_key_purpose(int block);
const esp_partition_t *esp_ota_get_running_partition(void);
const esp_partition_t *esp_ota_get_boot_partition(void);
esp_err_t esp_ota_get_partition_description(const esp_partition_t *, esp_app_desc_t *);
esp_err_t esp_ota_get_state_partition(const esp_partition_t *, esp_ota_img_states_t *);
const esp_partition_t *esp_partition_find_first(unsigned, unsigned, const char *);
esp_err_t esp_partition_read_raw(const esp_partition_t *, size_t, void *, size_t);
esp_err_t esp_partition_write(const esp_partition_t *, size_t, const void *, size_t);
nvs_sec_scheme_t *nvs_flash_get_default_security_scheme(void);
esp_err_t nvs_flash_read_security_cfg_v2(nvs_sec_scheme_t *, nvs_sec_cfg_t *);
esp_err_t nvs_flash_read_security_cfg(const esp_partition_t *, nvs_sec_cfg_t *);
uint32_t esp_rom_crc32_le(uint32_t, const uint8_t *, uint32_t);
void mbedtls_sha256_init(mbedtls_sha256_context *);
void mbedtls_sha256_free(mbedtls_sha256_context *);
int mbedtls_sha256_starts(mbedtls_sha256_context *, int);
int mbedtls_sha256_update(mbedtls_sha256_context *, const uint8_t *, size_t);
int mbedtls_sha256_finish(mbedtls_sha256_context *, uint8_t *);
#endif
