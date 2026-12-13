#ifndef COMPANION_S3_ESP_SR_AFE_CONTRACT_H
#define COMPANION_S3_ESP_SR_AFE_CONTRACT_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    const char *input_format;
    uint32_t sample_rate_hz;
    bool wakenet_enabled;
    bool aec_enabled;
    bool noise_suppression_enabled;
    bool vad_enabled;
    bool agc_enabled;
    bool prefer_psram;
} companion_s3_esp_sr_afe_profile_t;

bool companion_s3_esp_sr_afe_profile_init(companion_s3_esp_sr_afe_profile_t *profile);

#endif
