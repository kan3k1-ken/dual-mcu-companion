#ifndef COMPANION_U5_LVGL_PORT_H
#define COMPANION_U5_LVGL_PORT_H

#include "u5_display_port.h"
#include "u5_touch_port.h"

#include <stdbool.h>
#include <stdatomic.h>
#include <stdint.h>

/* Keep one draw buffer for strict DMA ownership. STM32U5's GPDMA BNDT field
 * is a 16-bit byte count; with RGB565, 100 lines produce 64,000 bytes. */
#define COMPANION_U5_LVGL_DRAW_BUFFER_LINES 100U
#define COMPANION_U5_LVGL_DRAW_BUFFER_PIXELS                                                       \
    (COMPANION_U5_DISPLAY_WIDTH * COMPANION_U5_LVGL_DRAW_BUFFER_LINES)
#define COMPANION_U5_LVGL_DRAW_BUFFER_BYTES                                                        \
    (COMPANION_U5_LVGL_DRAW_BUFFER_PIXELS * sizeof(uint16_t))
#define COMPANION_U5_LVGL_SPI_CLOCK_HZ 40000000U
#define COMPANION_U5_LVGL_PIXEL_BITS 16U
#define COMPANION_U5_LVGL_DMA_GUARD_MS 8U
#define COMPANION_U5_LVGL_DMA_WAIT_TIMEOUT_MAX_MS 100U

_Static_assert(COMPANION_U5_LVGL_DRAW_BUFFER_BYTES <= UINT16_MAX,
               "LVGL RGB565 buffer exceeds STM32U5 GPDMA byte-count limit");

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    companion_u5_display_port_t display;
    companion_u5_touch_port_t touch;
    uint32_t tick_ms;
    bool initialized;
} companion_u5_lvgl_port_t;

/* The optional target registration owns LVGL's display/input descriptors and
 * fixed draw buffers. The injected transport remains the only path that can
 * start a panel transaction, so no board pin or device-address assumption is
 * made here. */
typedef struct {
    companion_u5_lvgl_port_t core;
    bool display_registered;
    bool input_registered;
    /* DMA callbacks only publish this terminal result. LVGL is advanced from
     * the UI task in companion_u5_lvgl_target_port_tick(). */
    atomic_bool flush_completion_claimed;
    atomic_bool flush_completion_pending;
    atomic_bool flush_completion_succeeded;
    atomic_uint_fast32_t flush_completion_transaction_id;
    bool (*abort_flush)(void *context);
    void *abort_context;
    uint32_t dma_clock_hz;
    uint32_t (*wait_clock_ms)(void *context);
    void (*wait_yield)(void *context);
    void *wait_context;
} companion_u5_lvgl_target_port_t;

typedef uint32_t (*companion_u5_lvgl_wait_clock_fn)(void *context);
typedef void (*companion_u5_lvgl_wait_yield_fn)(void *context);

bool companion_u5_lvgl_port_init(companion_u5_lvgl_port_t *port,
                                 companion_u5_display_start_flush_fn start_flush,
                                 void *display_context, companion_u5_touch_rotation_t rotation);
uint32_t companion_u5_lvgl_port_tick(companion_u5_lvgl_port_t *port, uint32_t elapsed_ms);
bool companion_u5_lvgl_target_port_init(companion_u5_lvgl_target_port_t *port,
                                        companion_u5_display_start_flush_fn start_flush,
                                        void *display_context,
                                        companion_u5_touch_rotation_t rotation);
/* Starts one display transaction and quarantines any terminal callback that
 * raced a transport-start failure before the caller can submit another frame. */
bool companion_u5_lvgl_target_port_flush(companion_u5_lvgl_target_port_t *port,
                                         const companion_u5_display_area_t *area,
                                         const uint16_t *pixels);
void companion_u5_lvgl_target_port_set_abort(companion_u5_lvgl_target_port_t *port,
                                             bool (*abort_flush)(void *context), void *context);
void companion_u5_lvgl_target_port_set_wait_hooks(companion_u5_lvgl_target_port_t *port,
                                                  companion_u5_lvgl_wait_clock_fn clock_ms,
                                                  companion_u5_lvgl_wait_yield_fn yield,
                                                  void *context);
uint32_t companion_u5_lvgl_dma_wait_budget_ms(uint32_t pixel_count, uint32_t spi_clock_hz);
bool companion_u5_lvgl_target_port_abort_flush(companion_u5_lvgl_target_port_t *port);
void companion_u5_lvgl_target_port_complete_flush(companion_u5_lvgl_target_port_t *port,
                                                  uint32_t transaction_id, bool succeeded);
bool companion_u5_lvgl_target_port_accept_touch(companion_u5_lvgl_target_port_t *port,
                                                companion_u5_touch_read_status_t status,
                                                const companion_u5_touch_sample_t *sample);
void companion_u5_lvgl_target_port_tick(companion_u5_lvgl_target_port_t *port, uint32_t elapsed_ms);

#ifdef __cplusplus
}
#endif

#endif
