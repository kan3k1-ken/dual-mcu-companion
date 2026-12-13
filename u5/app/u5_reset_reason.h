#ifndef COMPANION_U5_RESET_REASON_H
#define COMPANION_U5_RESET_REASON_H

#include <stdint.h>

#define COMPANION_U5_RESET_SOURCE_UNKNOWN UINT32_C(0x80000000)

/* Stable product-level reset-source bits. The raw HAL encoding never leaves
 * the target adapter, so host logic remains portable and deterministic. */
enum {
    COMPANION_U5_RESET_SOURCE_PIN = 1U << 0,
    COMPANION_U5_RESET_SOURCE_BROWNOUT = 1U << 1,
    COMPANION_U5_RESET_SOURCE_SOFTWARE = 1U << 2,
    COMPANION_U5_RESET_SOURCE_IWDG = 1U << 3,
    COMPANION_U5_RESET_SOURCE_WWDG = 1U << 4,
    COMPANION_U5_RESET_SOURCE_LOW_POWER = 1U << 5,
    COMPANION_U5_RESET_SOURCE_OPTION_BYTES = 1U << 6
};

/* Returns known bits unchanged, or UNKNOWN when no known source is present. */
uint32_t companion_u5_reset_reason_decode(uint32_t source_mask);

#endif
