#include "u5_lvgl_port.h"

#include <stdint.h>
#include <stddef.h>

uint32_t companion_u5_lvgl_dma_wait_budget_ms(uint32_t pixel_count, uint32_t spi_clock_hz) {
    uint64_t wire_bits;
    uint64_t wire_ms;
    uint64_t budget_ms;

    if (pixel_count == 0U || spi_clock_hz == 0U) {
        return 0U;
    }
    wire_bits = (uint64_t)pixel_count * COMPANION_U5_LVGL_PIXEL_BITS;
    wire_ms = (wire_bits * 1000U + (uint64_t)spi_clock_hz - 1U) / spi_clock_hz;
    budget_ms = wire_ms + COMPANION_U5_LVGL_DMA_GUARD_MS;
    if (budget_ms > COMPANION_U5_LVGL_DMA_WAIT_TIMEOUT_MAX_MS) {
        return COMPANION_U5_LVGL_DMA_WAIT_TIMEOUT_MAX_MS;
    }
    return (uint32_t)budget_ms;
}

#if defined(COMPANION_LVGL_AVAILABLE) && COMPANION_LVGL_AVAILABLE
#include "lvgl.h"
#include "lvgl_sw_blend.h"

extern volatile uint32_t g_u5_lcd_flush_wait_ticks_last;
extern volatile uint32_t g_u5_lcd_flush_wait_ticks_max;
extern volatile uint32_t g_u5_lcd_flush_wait_ticks_accum_last;
extern volatile uint32_t g_u5_lcd_flush_wait_ticks_accum_max;
extern volatile uint32_t g_u5_lcd_flush_wait_ticks_accum_current;

#define COMPANION_U5_LVGL_DMA_WAIT_FALLBACK_POLLS 100000U

static lv_color_t g_draw_buffer_a[COMPANION_U5_DISPLAY_WIDTH * COMPANION_U5_LVGL_DRAW_BUFFER_LINES];
static lv_disp_draw_buf_t g_draw_buffer;
static lv_disp_drv_t g_display_driver;
static lv_indev_drv_t g_input_driver;

static void wait_cb(lv_disp_drv_t *driver) {
    companion_u5_lvgl_target_port_t *port;
    uint32_t polls = 0U;
    uint32_t start_ms = 0U;
    uint32_t budget_ms = 0U;
    bool timed_wait = false;
    uint32_t wait_elapsed_ms = 0U;

    if (driver == NULL) {
        return;
    }
    port = driver->user_data;
    if (port != NULL) {
        /* LVGL may call this while the only draw buffer is still owned by
         * SPI DMA.  A single poll lets LVGL reuse that buffer and produces
         * the stale bottom band seen after PIN -> MENU.  Stay in the UI task
         * until the ISR has published and we have consumed the terminal
         * completion; the transport completion path is the bounded hardware
         * transaction and does not call back into LVGL. */
        budget_ms = companion_u5_lvgl_dma_wait_budget_ms(COMPANION_U5_LVGL_DRAW_BUFFER_PIXELS,
                                                         port->dma_clock_hz);
        if (port->wait_clock_ms != NULL && budget_ms != 0U) {
            start_ms = port->wait_clock_ms(port->wait_context);
            timed_wait = true;
        }
        while (atomic_load_explicit(&port->core.display.busy, memory_order_acquire)) {
            companion_u5_lvgl_target_port_tick(port, 0U);
            if (!atomic_load_explicit(&port->core.display.busy, memory_order_acquire)) {
                break;
            }
            if (timed_wait &&
                (uint32_t)(port->wait_clock_ms(port->wait_context) - start_ms) >= budget_ms) {
                break;
            }
            if (!timed_wait && polls++ >= COMPANION_U5_LVGL_DMA_WAIT_FALLBACK_POLLS) {
                break;
            }
            if (port->wait_yield != NULL) {
                port->wait_yield(port->wait_context);
            }
        }
        if (timed_wait) {
            wait_elapsed_ms = (uint32_t)(port->wait_clock_ms(port->wait_context) - start_ms);
            g_u5_lcd_flush_wait_ticks_last = wait_elapsed_ms;
            if (UINT32_MAX - g_u5_lcd_flush_wait_ticks_accum_current < wait_elapsed_ms) {
                g_u5_lcd_flush_wait_ticks_accum_current = UINT32_MAX;
            } else {
                g_u5_lcd_flush_wait_ticks_accum_current += wait_elapsed_ms;
            }
            g_u5_lcd_flush_wait_ticks_accum_last = g_u5_lcd_flush_wait_ticks_accum_current;
            if (g_u5_lcd_flush_wait_ticks_accum_current > g_u5_lcd_flush_wait_ticks_accum_max) {
                g_u5_lcd_flush_wait_ticks_accum_max = g_u5_lcd_flush_wait_ticks_accum_current;
            }
            if (wait_elapsed_ms > g_u5_lcd_flush_wait_ticks_max) {
                g_u5_lcd_flush_wait_ticks_max = wait_elapsed_ms;
            }
        } else {
            g_u5_lcd_flush_wait_ticks_last = 0U;
        }
        if (atomic_load_explicit(&port->core.display.busy, memory_order_acquire)) {
            /* A missing terminal IRQ is a transport failure, never a reason
             * to spin forever.  The platform hook synchronously aborts SPI;
             * only then can we terminate and release this LVGL region. */
            (void)companion_u5_lvgl_target_port_abort_flush(port);
            companion_u5_lvgl_target_port_tick(port, 0U);
        }
    }
}

static void flush_cb(lv_disp_drv_t *driver, const lv_area_t *area, lv_color_t *colors) {
    companion_u5_lvgl_target_port_t *port;
    companion_u5_display_area_t flush_area;

    if (driver == NULL || area == NULL || colors == NULL) {
        return;
    }
    port = driver->user_data;
    if (port == NULL) {
        lv_disp_flush_ready(driver);
        return;
    }
    flush_area = (companion_u5_display_area_t){.x1 = (int16_t)area->x1,
                                               .y1 = (int16_t)area->y1,
                                               .x2 = (int16_t)area->x2,
                                               .y2 = (int16_t)area->y2};
    if (!companion_u5_lvgl_target_port_flush(port, &flush_area, (const uint16_t *)colors)) {
        /* A start rejection while the previous DMA transaction is still busy
         * does not release the shared draw buffer. Only a rejection that left
         * the transport idle (invalid input or a synchronous start failure) is
         * safe to report to LVGL here. */
        if (!atomic_load_explicit(&port->core.display.busy, memory_order_acquire)) {
            lv_disp_flush_ready(driver);
        }
    } else {
        /* The target transport starts a GPDMA pixel transfer and releases
         * LVGL from the terminal SPI callback. The next UI cadence consumes
         * that completion and calls lv_disp_flush_ready; doing it here would
         * race the DMA and re-enter LVGL while the draw buffer is in flight. */
        companion_u5_lvgl_target_port_tick(port, 0U);
    }
}

static void read_cb(lv_indev_drv_t *driver, lv_indev_data_t *data) {
    companion_u5_lvgl_target_port_t *port;
    companion_u5_touch_state_t touch;

    if (driver == NULL || data == NULL) {
        return;
    }
    port = driver->user_data;
    if (port == NULL || !companion_u5_touch_port_read(&port->core.touch, &touch)) {
        data->state = LV_INDEV_STATE_REL;
        return;
    }
    data->point.x = touch.x;
    data->point.y = touch.y;
    data->state = touch.pressed ? LV_INDEV_STATE_PR : LV_INDEV_STATE_REL;
}
#endif

bool companion_u5_lvgl_port_init(companion_u5_lvgl_port_t *port,
                                 companion_u5_display_start_flush_fn start_flush,
                                 void *display_context, companion_u5_touch_rotation_t rotation) {
    if (port == NULL || start_flush == NULL)
        return false;
    port->tick_ms = 0U;
    port->initialized = false;
    companion_u5_display_port_init(&port->display, start_flush, display_context);
    companion_u5_touch_port_init(&port->touch, rotation);
    port->initialized = true;
    return true;
}

static void discard_failed_start_completion(companion_u5_lvgl_target_port_t *port) {
    if (port == NULL || atomic_load_explicit(&port->core.display.busy, memory_order_acquire) ||
        atomic_load_explicit(&port->core.display.completion_pending, memory_order_acquire)) {
        return;
    }
    /* A transport callback can race the start function's false return.  The
     * display port has already dropped ownership in that case; discard the
     * target-side publication before the next transaction can arm the same
     * draw buffer. */
    atomic_store_explicit(&port->flush_completion_pending, false, memory_order_release);
    atomic_store_explicit(&port->flush_completion_claimed, false, memory_order_release);
    atomic_store_explicit(&port->flush_completion_succeeded, false, memory_order_relaxed);
    atomic_store_explicit(&port->flush_completion_transaction_id, 0U, memory_order_relaxed);
}

bool companion_u5_lvgl_target_port_flush(companion_u5_lvgl_target_port_t *port,
                                         const companion_u5_display_area_t *area,
                                         const uint16_t *pixels) {
    bool started;
    if (port == NULL) {
        return false;
    }
    /* A terminal result is normally consumed by the UI task before the next
     * flush.  If task scheduling lets the next flush begin in the narrow
     * interval after display ownership was released but before the old claim
     * bit was cleared, quarantine that already-idle result here.  Never touch
     * these fields while display ownership is still active: an in-flight DMA
     * callback must retain its transaction generation and claim. */
    if (!atomic_load_explicit(&port->core.display.busy, memory_order_acquire) &&
        !atomic_load_explicit(&port->core.display.completion_pending, memory_order_acquire)) {
        atomic_store_explicit(&port->flush_completion_pending, false, memory_order_release);
        atomic_store_explicit(&port->flush_completion_claimed, false, memory_order_release);
        atomic_store_explicit(&port->flush_completion_succeeded, false, memory_order_relaxed);
        atomic_store_explicit(&port->flush_completion_transaction_id, 0U, memory_order_relaxed);
    }
    started = companion_u5_display_port_flush(&port->core.display, area, pixels);
    if (!started) {
        discard_failed_start_completion(port);
    }
    return started;
}

uint32_t companion_u5_lvgl_port_tick(companion_u5_lvgl_port_t *port, uint32_t elapsed_ms) {
    if (port == NULL || !port->initialized)
        return 0U;
    port->tick_ms += elapsed_ms;
    return port->tick_ms;
}

bool companion_u5_lvgl_target_port_init(companion_u5_lvgl_target_port_t *port,
                                        companion_u5_display_start_flush_fn start_flush,
                                        void *display_context,
                                        companion_u5_touch_rotation_t rotation) {
    if (port == NULL ||
        !companion_u5_lvgl_port_init(&port->core, start_flush, display_context, rotation)) {
        return false;
    }
    port->display_registered = false;
    port->input_registered = false;
    atomic_init(&port->flush_completion_claimed, false);
    atomic_init(&port->flush_completion_pending, false);
    atomic_init(&port->flush_completion_succeeded, false);
    atomic_init(&port->flush_completion_transaction_id, 0U);
    port->abort_flush = NULL;
    port->abort_context = NULL;
    port->dma_clock_hz = COMPANION_U5_LVGL_SPI_CLOCK_HZ;
    port->wait_clock_ms = NULL;
    port->wait_yield = NULL;
    port->wait_context = NULL;
#if defined(COMPANION_LVGL_AVAILABLE) && COMPANION_LVGL_AVAILABLE
    /* Keep rendering and the asynchronous SPI DMA transaction strictly
     * serial until the page-transition tearing fault is closed.  With a
     * second buffer LVGL can start drawing the next slice while the target
     * still owns the previous slice, which is exactly the stale bottom-band
     * failure observed after PIN -> MENU.  The wait callback still drains
     * the terminal DMA result in the UI task before the next slice starts. */
    lv_disp_draw_buf_init(&g_draw_buffer, g_draw_buffer_a, NULL,
                          COMPANION_U5_LVGL_DRAW_BUFFER_PIXELS);
    lv_disp_drv_init(&g_display_driver);
    g_display_driver.draw_ctx_init = companion_u5_lvgl_sw_draw_ctx_init;
    g_display_driver.hor_res = COMPANION_U5_DISPLAY_WIDTH;
    g_display_driver.ver_res = COMPANION_U5_DISPLAY_HEIGHT;
    g_display_driver.flush_cb = flush_cb;
    g_display_driver.wait_cb = wait_cb;
    g_display_driver.draw_buf = &g_draw_buffer;
    g_display_driver.user_data = port;
    if (lv_disp_drv_register(&g_display_driver) == NULL) {
        return false;
    }
    port->display_registered = true;
    lv_indev_drv_init(&g_input_driver);
    g_input_driver.type = LV_INDEV_TYPE_POINTER;
    g_input_driver.read_cb = read_cb;
    g_input_driver.user_data = port;
    if (lv_indev_drv_register(&g_input_driver) == NULL) {
        return false;
    }
    port->input_registered = true;
#endif
    return true;
}

void companion_u5_lvgl_target_port_set_abort(companion_u5_lvgl_target_port_t *port,
                                             bool (*abort_flush)(void *context), void *context) {
    if (port == NULL) {
        return;
    }
    port->abort_flush = abort_flush;
    port->abort_context = context;
}

void companion_u5_lvgl_target_port_set_wait_hooks(companion_u5_lvgl_target_port_t *port,
                                                  companion_u5_lvgl_wait_clock_fn clock_ms,
                                                  companion_u5_lvgl_wait_yield_fn yield,
                                                  void *context) {
    if (port == NULL) {
        return;
    }
    port->wait_clock_ms = clock_ms;
    port->wait_yield = yield;
    port->wait_context = context;
}

bool companion_u5_lvgl_target_port_abort_flush(companion_u5_lvgl_target_port_t *port) {
    if (port == NULL || !atomic_load_explicit(&port->core.display.busy, memory_order_acquire)) {
        return false;
    }
    if (port->abort_flush == NULL || !port->abort_flush(port->abort_context)) {
        return false;
    }
    /* Keep the display-port transaction marked busy until the normal task
     * context tick consumes this terminal failure.  Clearing it here would
     * make companion_u5_display_port_complete() reject the result. */
    /* Claim the terminal result before publishing it.  A late IRQ that races
     * the synchronous abort must not turn this intentionally failed transfer
     * back into a success or release it twice. */
    atomic_store_explicit(&port->flush_completion_claimed, true, memory_order_release);
    atomic_store_explicit(&port->flush_completion_transaction_id,
                          companion_u5_display_port_current_transaction_id(&port->core.display),
                          memory_order_relaxed);
    atomic_store_explicit(&port->flush_completion_succeeded, false, memory_order_relaxed);
    atomic_store_explicit(&port->flush_completion_pending, true, memory_order_release);
    return true;
}

void companion_u5_lvgl_target_port_complete_flush(companion_u5_lvgl_target_port_t *port,
                                                  uint32_t transaction_id, bool succeeded) {
    const uint32_t active_transaction_id =
        port == NULL ? 0U : companion_u5_display_port_current_transaction_id(&port->core.display);

    if (port == NULL) {
        return;
    }
    /* This function is called by the SPI/DMA ISR on the target. Do not call
     * LVGL or mutate its driver state from interrupt context. */
    if (transaction_id == 0U || transaction_id != active_transaction_id ||
        !atomic_load_explicit(&port->core.display.busy, memory_order_acquire) ||
        !atomic_load_explicit(&port->core.display.completion_pending, memory_order_acquire)) {
        return;
    }
    if (port->core.display.busy && port->core.display.completion_pending) {
        bool expected = false;
        /* The first terminal callback owns the result. A late error/completion
         * callback must not be allowed to release or poison a later flush. */
        if (atomic_compare_exchange_strong_explicit(&port->flush_completion_claimed, &expected,
                                                    true, memory_order_acq_rel,
                                                    memory_order_acquire)) {
            atomic_store_explicit(&port->flush_completion_transaction_id, transaction_id,
                                  memory_order_relaxed);
            atomic_store_explicit(&port->flush_completion_succeeded, succeeded,
                                  memory_order_relaxed);
            atomic_store_explicit(&port->flush_completion_pending, true, memory_order_release);
        }
    }
}

bool companion_u5_lvgl_target_port_accept_touch(companion_u5_lvgl_target_port_t *port,
                                                companion_u5_touch_read_status_t status,
                                                const companion_u5_touch_sample_t *sample) {
    return port != NULL && companion_u5_touch_port_accept(&port->core.touch, status, sample);
}

void companion_u5_lvgl_target_port_tick(companion_u5_lvgl_target_port_t *port,
                                        uint32_t elapsed_ms) {
    bool completion_pending;
    bool completion_succeeded;
    uint32_t completion_transaction_id;

    if (port == NULL) {
        return;
    }
    (void)companion_u5_lvgl_port_tick(&port->core, elapsed_ms);
#if defined(COMPANION_LVGL_AVAILABLE) && COMPANION_LVGL_AVAILABLE
    lv_tick_inc(elapsed_ms);
#endif
    completion_pending =
        atomic_exchange_explicit(&port->flush_completion_pending, false, memory_order_acq_rel);
    if (!completion_pending) {
        return;
    }
    completion_succeeded =
        atomic_load_explicit(&port->flush_completion_succeeded, memory_order_acquire);
    completion_transaction_id = (uint32_t)atomic_load_explicit(
        &port->flush_completion_transaction_id, memory_order_acquire);
    {
        const bool display_completed = companion_u5_display_port_complete_result(
            &port->core.display, completion_transaction_id, completion_succeeded);
        atomic_store_explicit(&port->flush_completion_claimed, false, memory_order_release);
#if defined(COMPANION_LVGL_AVAILABLE) && COMPANION_LVGL_AVAILABLE
        if (port->display_registered) {
            if (display_completed) {
                /* A failed transfer is terminal too. Keep the error state for
                 * recovery diagnostics, but release LVGL's buffer so one failed
                 * SPI transaction cannot permanently stall the UI task. A stale
                 * or otherwise rejected callback never owns this release. */
                lv_disp_flush_ready(&g_display_driver);
            }
        }
#else
        (void)display_completed;
#endif
    }
}
