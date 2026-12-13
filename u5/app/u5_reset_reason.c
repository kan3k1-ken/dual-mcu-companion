#include "u5_reset_reason.h"

uint32_t companion_u5_reset_reason_decode(uint32_t source_mask) {
    const uint32_t known = COMPANION_U5_RESET_SOURCE_PIN | COMPANION_U5_RESET_SOURCE_BROWNOUT |
                           COMPANION_U5_RESET_SOURCE_SOFTWARE | COMPANION_U5_RESET_SOURCE_IWDG |
                           COMPANION_U5_RESET_SOURCE_WWDG | COMPANION_U5_RESET_SOURCE_LOW_POWER |
                           COMPANION_U5_RESET_SOURCE_OPTION_BYTES;
    const uint32_t decoded = source_mask & known;
    return decoded != 0U ? decoded : COMPANION_U5_RESET_SOURCE_UNKNOWN;
}
