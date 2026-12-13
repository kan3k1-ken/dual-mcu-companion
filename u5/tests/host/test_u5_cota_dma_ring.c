#include "u5_cota_dma_ring.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>

int main(void) {
    companion_u5_cota_dma_ring_t ring;
    uint32_t total = 0U;

    companion_u5_cota_dma_ring_init(&ring);
    assert(companion_u5_cota_dma_ring_observe(&ring, 128U, 0U, 2048U, &total) ==
           COMPANION_U5_COTA_DMA_RING_OK);
    assert(total == 128U);
    assert(companion_u5_cota_dma_ring_consume(&ring, 128U, total) == COMPANION_U5_COTA_DMA_RING_OK);

    assert(companion_u5_cota_dma_ring_observe(&ring, 32U, 1U, 2048U, &total) ==
           COMPANION_U5_COTA_DMA_RING_OK);
    assert(total == 2080U);
    assert(companion_u5_cota_dma_ring_consume(&ring, 1952U, total) ==
           COMPANION_U5_COTA_DMA_RING_OK);
    assert(companion_u5_cota_dma_ring_observe(&ring, 32U, 2U, 2048U, &total) ==
           COMPANION_U5_COTA_DMA_RING_OK);
    assert(total == 4128U);

    companion_u5_cota_dma_ring_init(&ring);
    assert(companion_u5_cota_dma_ring_observe(&ring, 1U, 2U, 2048U, &total) ==
           COMPANION_U5_COTA_DMA_RING_OVERRUN);
    assert(companion_u5_cota_dma_ring_observe(&ring, 2048U, 0U, 2048U, &total) ==
           COMPANION_U5_COTA_DMA_RING_INVALID);
    assert(companion_u5_cota_dma_ring_consume(&ring, 1U, 0U) == COMPANION_U5_COTA_DMA_RING_INVALID);

    puts("U5 COTA DMA ring: producer progress, wrap, overrun and consumer bounds PASS.");
    return 0;
}
