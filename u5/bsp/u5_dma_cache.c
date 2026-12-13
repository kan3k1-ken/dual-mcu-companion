#include "u5_dma_cache.h"

#include <stddef.h>

#if defined(STM32U575xx)
#include "stm32u5xx_hal.h"
#endif

#if defined(HAL_DCACHE_MODULE_ENABLED)
#error "STM32U5 data-cache support needs an explicit DMA maintenance implementation"
#endif

bool companion_u5_dma_cache_prepare_tx(const void *address, uint32_t byte_count) {
    if (address == NULL || byte_count == 0U) {
        return false;
    }
    /* The target contract deliberately does not enable DCACHE. Do not add a
     * silent no-op here if that configuration changes: the compile-time guard
     * above forces a real clean/alignment implementation first. */
    return true;
}
