#include "esp_sr_afe_contract.h"

#include <stddef.h>

bool companion_s3_esp_sr_afe_profile_init(companion_s3_esp_sr_afe_profile_t *profile) {
    if (profile == NULL) {
        return false;
    }
    *profile = (companion_s3_esp_sr_afe_profile_t){
        .input_format = "M",
        .sample_rate_hz = 16000U,
        .wakenet_enabled = true,
        .aec_enabled = false,
        .noise_suppression_enabled = false,
        .vad_enabled = false,
        .agc_enabled = false,
        .prefer_psram = true,
    };
    return true;
}
