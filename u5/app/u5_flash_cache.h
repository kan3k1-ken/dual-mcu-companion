#ifndef COMPANION_U5_FLASH_CACHE_H
#define COMPANION_U5_FLASH_CACHE_H

#include <stdbool.h>
#include <stdint.h>

/* STM32U575 routes both instruction fetches and internal-Flash data loads
 * through the C-AHB ICACHE. Internal Flash erase and quadword programming
 * bypass ICACHE without invalidating cached lines, so target Flash mutations
 * must invalidate ICACHE before readback verification or caller reads observe
 * the modified range. */
static inline bool companion_u5_flash_invalidate_icache(void) {
#if defined(COMPANION_U5_FLASH_CACHE_INVALIDATE_HOOK)
    return COMPANION_U5_FLASH_CACHE_INVALIDATE_HOOK();
#elif defined(ICACHE) && defined(ICACHE_CR_EN) && defined(ICACHE_CR_CACHEINV) &&                   \
    defined(ICACHE_SR_BUSYF) && defined(ICACHE_SR_BSYENDF) && defined(ICACHE_FCR_CBSYENDF)
    __DSB();
    if (READ_BIT(ICACHE->CR, ICACHE_CR_EN) != 0U) {
        uint32_t start = HAL_GetTick();
        while (READ_BIT(ICACHE->SR, ICACHE_SR_BUSYF) != 0U) {
            if ((HAL_GetTick() - start) > 10U) {
                if (READ_BIT(ICACHE->SR, ICACHE_SR_BUSYF) != 0U) {
                    return false;
                }
                break;
            }
        }
        WRITE_REG(ICACHE->FCR, ICACHE_FCR_CBSYENDF);
        SET_BIT(ICACHE->CR, ICACHE_CR_CACHEINV);
        start = HAL_GetTick();
        while (READ_BIT(ICACHE->SR, ICACHE_SR_BSYENDF) == 0U ||
               READ_BIT(ICACHE->SR, ICACHE_SR_BUSYF) != 0U) {
            if ((HAL_GetTick() - start) > 10U) {
                if (READ_BIT(ICACHE->SR, ICACHE_SR_BSYENDF) == 0U ||
                    READ_BIT(ICACHE->SR, ICACHE_SR_BUSYF) != 0U) {
                    return false;
                }
                break;
            }
        }
        WRITE_REG(ICACHE->FCR, ICACHE_FCR_CBSYENDF);
    }
    __DSB();
    __ISB();
    return true;
#else
    return true;
#endif
}

#endif
