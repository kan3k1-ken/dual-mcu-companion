#include "u5_reset_reason_target.h"

#include "stm32u5xx_hal.h"
#include "u5_reset_reason.h"

uint32_t companion_u5_target_reset_reason_read(void) {
    const uint32_t raw = HAL_RCC_GetResetSource();
    uint32_t source = 0U;

    if ((raw & RCC_FLAG_PINRST) != 0U) source |= COMPANION_U5_RESET_SOURCE_PIN;
    if ((raw & RCC_FLAG_BORRST) != 0U) source |= COMPANION_U5_RESET_SOURCE_BROWNOUT;
    if ((raw & RCC_FLAG_SFTRST) != 0U) source |= COMPANION_U5_RESET_SOURCE_SOFTWARE;
    if ((raw & RCC_FLAG_IWDGRST) != 0U) source |= COMPANION_U5_RESET_SOURCE_IWDG;
    if ((raw & RCC_FLAG_WWDGRST) != 0U) source |= COMPANION_U5_RESET_SOURCE_WWDG;
    if ((raw & RCC_FLAG_LPWRRST) != 0U) source |= COMPANION_U5_RESET_SOURCE_LOW_POWER;
    if ((raw & RCC_FLAG_OBLRST) != 0U) source |= COMPANION_U5_RESET_SOURCE_OPTION_BYTES;

    return companion_u5_reset_reason_decode(source);
}
