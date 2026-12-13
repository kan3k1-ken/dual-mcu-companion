#ifndef COMPANION_U5_ILI9341_TRANSPORT_H
#define COMPANION_U5_ILI9341_TRANSPORT_H

#include "u5_display_port.h"

#include <stdbool.h>
#include <stdatomic.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef bool (*companion_u5_ili9341_set_data_mode_fn)(void *context, bool data_mode);
typedef bool (*companion_u5_ili9341_write_blocking_fn)(void *context, const uint8_t *bytes,
                                                       uint32_t byte_count);
typedef bool (*companion_u5_ili9341_start_dma_fn)(void *context, const uint16_t *pixels,
                                                  uint32_t byte_count);
typedef void (*companion_u5_ili9341_delay_ms_fn)(void *context, uint32_t delay_ms);

typedef struct {
    companion_u5_ili9341_set_data_mode_fn set_data_mode;
    companion_u5_ili9341_write_blocking_fn write_blocking;
    companion_u5_ili9341_start_dma_fn start_dma;
    void *context;
    atomic_bool transfer_active;
} companion_u5_ili9341_transport_t;

void companion_u5_ili9341_transport_init(companion_u5_ili9341_transport_t *transport,
                                         companion_u5_ili9341_set_data_mode_fn set_data_mode,
                                         companion_u5_ili9341_write_blocking_fn write_blocking,
                                         companion_u5_ili9341_start_dma_fn start_dma,
                                         void *context);
bool companion_u5_ili9341_initialize(companion_u5_ili9341_transport_t *transport,
                                     companion_u5_ili9341_delay_ms_fn delay_ms);
bool companion_u5_ili9341_transport_start(companion_u5_ili9341_transport_t *transport,
                                          const companion_u5_display_area_t *area,
                                          const uint16_t *pixels, uint32_t byte_count);
void companion_u5_ili9341_transport_complete(companion_u5_ili9341_transport_t *transport);

#ifdef __cplusplus
}
#endif

#endif
