#include "i2s_slot_contract.h"

uint32_t companion_s3_i2s_slot_mask_for_capture(bool stereo_diagnostic) {
    return stereo_diagnostic ? COMPANION_S3_I2S_SLOT_BOTH : COMPANION_S3_I2S_SLOT_LEFT;
}

uint32_t companion_s3_i2s_controller_id(void) { return 0U; }

bool companion_s3_i2s_idle_tx_zero_fill_required(void) { return true; }
