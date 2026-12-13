#ifndef COMPANION_COTA_STAGING_ESP_APP_FORMAT_STUB_H
#define COMPANION_COTA_STAGING_ESP_APP_FORMAT_STUB_H

#include <stdint.h>

#define ESP_IMAGE_HEADER_MAGIC 0xe9U
#define ESP_IMAGE_MAX_SEGMENTS 16U
#define ESP_CHIP_ID_ESP32S3 9U
#define ESP_APP_DESC_MAGIC_WORD 0xabcd5432U

typedef struct {
    uint8_t magic, segment_count, prefix[10];
    uint16_t chip_id;
    uint8_t reserved[9], hash_appended;
} esp_image_header_t;

typedef struct {
    uint32_t load_addr, data_len;
} esp_image_segment_header_t;

typedef struct {
    uint32_t magic_word, secure_version, reserv1[2];
    char version[32];
    uint8_t remaining[208];
} esp_app_desc_t;

_Static_assert(sizeof(esp_image_header_t) == 24U, "ESP header ABI");
_Static_assert(sizeof(esp_image_segment_header_t) == 8U, "ESP segment ABI");
_Static_assert(sizeof(esp_app_desc_t) == 256U, "ESP descriptor ABI");

#endif
