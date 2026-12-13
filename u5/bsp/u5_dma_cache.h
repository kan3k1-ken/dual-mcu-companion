#ifndef COMPANION_U5_DMA_CACHE_H
#define COMPANION_U5_DMA_CACHE_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* STM32U575 V1 keeps the HAL DCACHE module disabled. Normal target RAM is
 * therefore coherent for the SPI DMA read path. Enabling DCACHE requires a
 * reviewed maintenance implementation before this policy may change. */
#define COMPANION_U5_DMA_DATA_CACHE_POLICY_DISABLED 1U

bool companion_u5_dma_cache_prepare_tx(const void *address, uint32_t byte_count);

#ifdef __cplusplus
}
#endif

#endif
