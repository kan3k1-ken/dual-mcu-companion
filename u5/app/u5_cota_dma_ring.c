#include "u5_cota_dma_ring.h"

#include <limits.h>
#include <stddef.h>

void companion_u5_cota_dma_ring_init(companion_u5_cota_dma_ring_t *ring) {
    if (ring == NULL) {
        return;
    }
    ring->producer_epoch = 0U;
    ring->consumed_total = 0U;
    ring->last_position = 0U;
}

companion_u5_cota_dma_ring_result_t
companion_u5_cota_dma_ring_observe(companion_u5_cota_dma_ring_t *ring, uint32_t position,
                                   uint32_t callback_wraps, uint32_t capacity,
                                   uint32_t *producer_total) {
    uint32_t total;

    if (ring == NULL || producer_total == NULL || capacity == 0U || position >= capacity) {
        return COMPANION_U5_COTA_DMA_RING_INVALID;
    }
    if (callback_wraps > ring->producer_epoch) {
        ring->producer_epoch = callback_wraps;
    } else if (position < ring->last_position) {
        if (ring->producer_epoch == UINT32_MAX) {
            return COMPANION_U5_COTA_DMA_RING_INVALID;
        }
        ++ring->producer_epoch;
    }
    ring->last_position = position;
    if (ring->producer_epoch > UINT32_MAX / capacity) {
        return COMPANION_U5_COTA_DMA_RING_INVALID;
    }
    total = ring->producer_epoch * capacity + position;
    if (total < ring->consumed_total || total - ring->consumed_total > capacity) {
        return COMPANION_U5_COTA_DMA_RING_OVERRUN;
    }
    *producer_total = total;
    return COMPANION_U5_COTA_DMA_RING_OK;
}

companion_u5_cota_dma_ring_result_t
companion_u5_cota_dma_ring_consume(companion_u5_cota_dma_ring_t *ring, uint32_t bytes,
                                   uint32_t producer_total) {
    if (ring == NULL || producer_total < ring->consumed_total ||
        bytes > producer_total - ring->consumed_total) {
        return COMPANION_U5_COTA_DMA_RING_INVALID;
    }
    ring->consumed_total += bytes;
    return COMPANION_U5_COTA_DMA_RING_OK;
}
