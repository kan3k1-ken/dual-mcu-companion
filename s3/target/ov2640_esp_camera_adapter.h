#ifndef COMPANION_S3_OV2640_ESP_CAMERA_ADAPTER_H
#define COMPANION_S3_OV2640_ESP_CAMERA_ADAPTER_H

#include "camera_target_backend.h"
#include "ov2640_target_binding.h"

#include <stdbool.h>

typedef struct {
    companion_s3_ov2640_target_config_t config;
    bool initialized;
} companion_s3_ov2640_esp_camera_adapter_t;

/**
 * Owner: S3 target startup/service coordinator task. Input is copied and
 * validated. This function does not access camera hardware. Initialization
 * remains impossible until a separately verified caller sets
 * physical_binding_released after named HIL evidence exists.
 */
bool companion_s3_ov2640_esp_camera_adapter_init(companion_s3_ov2640_esp_camera_adapter_t *adapter,
                                                 const companion_s3_ov2640_target_config_t *config);

const companion_s3_camera_target_ops_t *companion_s3_ov2640_esp_camera_adapter_ops(void);

#endif
