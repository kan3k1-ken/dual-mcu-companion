#ifndef COMPANION_S3_OV2640_TARGET_BINDING_H
#define COMPANION_S3_OV2640_TARGET_BINDING_H

#include <stdbool.h>
#include <stdint.h>

#define COMPANION_S3_OV2640_DATA_PIN_COUNT (8U)
/* This module has a 12 MHz oscillator on the camera PCB and exposes no
 * external XCLK pad. The ESP32-S3 camera driver accepts pin_xclk=-1. */
#define COMPANION_S3_OV2640_XCLK_HZ (12000000U)
#define COMPANION_S3_OV2640_JPEG_QUALITY (12U)
/* Caller-owned bounded copy buffer for the locked default QVGA JPEG path. */
#define COMPANION_S3_OV2640_JPEG_BUFFER_CAPACITY (64U * 1024U)

typedef enum { COMPANION_S3_OV2640_FORMAT_JPEG = 0 } companion_s3_ov2640_format_t;

typedef enum {
    COMPANION_S3_OV2640_FRAME_QVGA = 0,
    COMPANION_S3_OV2640_FRAME_VGA
} companion_s3_ov2640_frame_size_t;

typedef struct {
    int siod_gpio;
    int sioc_gpio;
    int pwdn_gpio;
    int reset_gpio;
    int xclk_gpio;
    int pclk_gpio;
    int vsync_gpio;
    int href_gpio;
    int data_gpio[COMPANION_S3_OV2640_DATA_PIN_COUNT];
    companion_s3_ov2640_format_t format;
    companion_s3_ov2640_frame_size_t frame_size;
    uint32_t xclk_hz;
    uint8_t jpeg_quality;
    uint8_t frame_buffer_count;
    bool psram_required;
    bool on_demand_only;
    bool physical_binding_released;
} companion_s3_ov2640_target_config_t;

bool companion_s3_ov2640_target_config_get(companion_s3_ov2640_target_config_t *config);
bool companion_s3_ov2640_target_config_valid(const companion_s3_ov2640_target_config_t *config);
bool companion_s3_ov2640_target_can_start(const companion_s3_ov2640_target_config_t *config);

#endif
