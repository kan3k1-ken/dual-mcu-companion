#ifndef COMPANION_S3_COTA_HEALTH_NVS_H
#define COMPANION_S3_COTA_HEALTH_NVS_H

#include "s3_cota_runtime_health.h"
#include "nvs.h"

typedef struct {
    companion_s3_cota_runtime_health_t owner;
    nvs_handle_t handle;
    uint8_t pending_slot;
    bool initialized, has_handle, writable, pending;
} companion_s3_cota_health_nvs_t;

bool companion_s3_cota_health_nvs_open(companion_s3_cota_health_nvs_t *target);
void companion_s3_cota_health_nvs_close(companion_s3_cota_health_nvs_t *target);

#endif
