#include "ov2640_target_binding.h"
#include "video_tuning.h"

#include <stddef.h>

#ifndef COMPANION_S3_HIL_CAMERA_ADMIT
#define COMPANION_S3_HIL_CAMERA_ADMIT 0
#endif

#ifndef COMPANION_S3_PRODUCT_CAMERA_ENABLED
#define COMPANION_S3_PRODUCT_CAMERA_ENABLED 0
#endif

static const companion_s3_ov2640_target_config_t LOCKED_CONFIG = {
    .siod_gpio = 3,
    .sioc_gpio = 8,
    .pwdn_gpio = 9,
    .reset_gpio = 41,
    .xclk_gpio = -1,
    .pclk_gpio = 15,
    .vsync_gpio = 16,
    .href_gpio = 21,
    /* GPIO35-37 are internal OPI PSRAM signals on the N16R8 module and
     * must never be exposed to the DVP bus. GPIO48 is usable only with the
     * board RGB bridge left open. */
    .data_gpio = {1, 2, 42, 47, 48, 38, 39, 40},
    .format = COMPANION_S3_OV2640_FORMAT_JPEG,
    .frame_size = COMPANION_S3_OV2640_FRAME_QVGA,
    .xclk_hz = COMPANION_S3_OV2640_XCLK_HZ,
    .jpeg_quality = COMPANION_S3_OV2640_JPEG_QUALITY,
    .frame_buffer_count = 1U,
    .psram_required = true,
    .on_demand_only = true,
    .physical_binding_released =
        (COMPANION_S3_PRODUCT_CAMERA_ENABLED != 0) || (COMPANION_S3_HIL_CAMERA_ADMIT != 0),
};

static bool pin_map_matches_locked_config(const companion_s3_ov2640_target_config_t *config) {
    static const int data_pins[COMPANION_S3_OV2640_DATA_PIN_COUNT] = {1, 2, 42, 47, 48, 38, 39, 40};

    if (config->siod_gpio != 3 || config->sioc_gpio != 8 || config->pwdn_gpio != 9 ||
        config->reset_gpio != 41 || config->xclk_gpio != -1 || config->pclk_gpio != 15 ||
        config->vsync_gpio != 16 || config->href_gpio != 21) {
        return false;
    }
    for (uint32_t i = 0U; i < COMPANION_S3_OV2640_DATA_PIN_COUNT; ++i) {
        if (config->data_gpio[i] != data_pins[i]) {
            return false;
        }
    }
    return true;
}

bool companion_s3_ov2640_target_config_get(companion_s3_ov2640_target_config_t *config) {
    if (config == NULL) {
        return false;
    }
    *config = LOCKED_CONFIG;
    return true;
}

bool companion_s3_ov2640_target_config_valid(const companion_s3_ov2640_target_config_t *config) {
    if (config == NULL || !pin_map_matches_locked_config(config) ||
        config->format != COMPANION_S3_OV2640_FORMAT_JPEG ||
        (config->frame_size != COMPANION_S3_OV2640_FRAME_QVGA &&
         config->frame_size != COMPANION_S3_OV2640_FRAME_VGA) ||
        config->xclk_hz != COMPANION_S3_OV2640_XCLK_HZ ||
        !companion_s3_video_quality_valid(config->jpeg_quality) ||
        config->frame_buffer_count != 1U || !config->psram_required || !config->on_demand_only) {
        return false;
    }
    return true;
}

bool companion_s3_ov2640_target_can_start(const companion_s3_ov2640_target_config_t *config) {
    return companion_s3_ov2640_target_config_valid(config) && config->physical_binding_released;
}
