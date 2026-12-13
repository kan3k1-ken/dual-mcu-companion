#ifndef COMPANION_U5_COTA_DMA_RING_H
#define COMPANION_U5_COTA_DMA_RING_H

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    COMPANION_U5_COTA_DMA_RING_OK = 0,
    COMPANION_U5_COTA_DMA_RING_INVALID = 1,
    COMPANION_U5_COTA_DMA_RING_OVERRUN = 2
} companion_u5_cota_dma_ring_result_t;

typedef struct {
    uint32_t producer_epoch;
    uint32_t consumed_total;
    uint32_t last_position;
} companion_u5_cota_dma_ring_t;

void companion_u5_cota_dma_ring_init(companion_u5_cota_dma_ring_t *ring);

/* Observe the hardware cursor and return the absolute producer position. */
companion_u5_cota_dma_ring_result_t
companion_u5_cota_dma_ring_observe(companion_u5_cota_dma_ring_t *ring, uint32_t position,
                                   uint32_t callback_wraps, uint32_t capacity,
                                   uint32_t *producer_total);

/* Commit bytes after the consumer has copied them out of the DMA ring. */
companion_u5_cota_dma_ring_result_t
companion_u5_cota_dma_ring_consume(companion_u5_cota_dma_ring_t *ring, uint32_t bytes,
                                   uint32_t producer_total);

#endif
