#include "u5_display_port.h"

#include <limits.h>
#include <stddef.h>

static bool next_transaction_id(companion_u5_display_port_t *port, uint32_t *transaction_id) {
    uint_fast32_t observed;

    if (port == NULL || transaction_id == NULL)
        return false;
    observed = atomic_load_explicit(&port->next_transaction_id, memory_order_relaxed);
    for (;;) {
        uint_fast32_t candidate;
        /* Transaction identifiers are carried by asynchronous callbacks. Do
         * not wrap and let a stale callback alias a future frame; exhaustion
         * is a deliberate fail-closed condition until the port is reinitialized. */
        if (observed >= UINT32_MAX)
            return false;
        candidate = observed + 1U;
        if (atomic_compare_exchange_weak_explicit(&port->next_transaction_id, &observed, candidate,
                                                  memory_order_relaxed, memory_order_relaxed)) {
            *transaction_id = (uint32_t)candidate;
            return true;
        }
    }
}

static bool clip_area(const companion_u5_display_area_t *input,
                      companion_u5_display_area_t *output) {
    if (input == NULL || output == NULL || input->x1 > input->x2 || input->y1 > input->y2)
        return false;
    *output = *input;
    if (output->x1 < 0)
        output->x1 = 0;
    if (output->y1 < 0)
        output->y1 = 0;
    if (output->x2 >= COMPANION_U5_DISPLAY_WIDTH)
        output->x2 = COMPANION_U5_DISPLAY_WIDTH - 1;
    if (output->y2 >= COMPANION_U5_DISPLAY_HEIGHT)
        output->y2 = COMPANION_U5_DISPLAY_HEIGHT - 1;
    return output->x1 <= output->x2 && output->y1 <= output->y2;
}

void companion_u5_display_port_init(companion_u5_display_port_t *port,
                                    companion_u5_display_start_flush_fn start_flush,
                                    void *context) {
    if (port != NULL) {
        port->start_flush = start_flush;
        port->context = context;
        atomic_init(&port->busy, false);
        atomic_init(&port->completion_pending, false);
        atomic_init(&port->next_transaction_id, 0U);
        atomic_init(&port->active_transaction_id, 0U);
    }
}

bool companion_u5_display_port_flush(companion_u5_display_port_t *port,
                                     const companion_u5_display_area_t *area,
                                     const uint16_t *pixels) {
    companion_u5_display_area_t clipped;
    uint32_t source_width;
    uint32_t source_offset_pixels;
    uint32_t width;
    uint32_t height;
    uint32_t bytes;
    uint32_t transaction_id;
    if (port == NULL || port->start_flush == NULL || pixels == NULL ||
        atomic_load_explicit(&port->busy, memory_order_acquire) || !clip_area(area, &clipped))
        return false;
    source_width = (uint32_t)(area->x2 - area->x1 + 1);
    if (source_width == 0U || (uint32_t)(area->y2 - area->y1 + 1) > UINT_MAX / source_width)
        return false;
    /* The callback takes one contiguous pixel span and has no source-stride
     * parameter. A horizontally clipped multi-row area is strided in the
     * original LVGL buffer, so forwarding it would make later rows incorrect. */
    if ((clipped.x1 != area->x1 || clipped.x2 != area->x2) && clipped.y1 != clipped.y2)
        return false;
    source_offset_pixels =
        (uint32_t)(clipped.y1 - area->y1) * source_width + (uint32_t)(clipped.x1 - area->x1);
    if (source_offset_pixels > UINT_MAX / sizeof(*pixels))
        return false;
    pixels += source_offset_pixels;
    width = (uint32_t)(clipped.x2 - clipped.x1 + 1);
    height = (uint32_t)(clipped.y2 - clipped.y1 + 1);
    if (height != 0U && width > UINT_MAX / height / sizeof(*pixels))
        return false;
    bytes = width * height * sizeof(*pixels);
    if (!next_transaction_id(port, &transaction_id))
        return false;
    atomic_store_explicit(&port->active_transaction_id, transaction_id, memory_order_release);
    atomic_store_explicit(&port->busy, true, memory_order_release);
    atomic_store_explicit(&port->completion_pending, true, memory_order_release);
    if (!port->start_flush(port->context, &clipped, pixels, bytes)) {
        atomic_store_explicit(&port->busy, false, memory_order_release);
        atomic_store_explicit(&port->completion_pending, false, memory_order_release);
        return false;
    }
    return true;
}

uint32_t companion_u5_display_port_current_transaction_id(const companion_u5_display_port_t *port) {
    if (port == NULL) {
        return 0U;
    }
    return (uint32_t)atomic_load_explicit(&port->active_transaction_id, memory_order_acquire);
}

bool companion_u5_display_port_complete_result(companion_u5_display_port_t *port,
                                               uint32_t transaction_id, bool succeeded) {
    if (port == NULL || !atomic_load_explicit(&port->busy, memory_order_acquire) ||
        !atomic_load_explicit(&port->completion_pending, memory_order_acquire) ||
        transaction_id == 0U ||
        transaction_id != companion_u5_display_port_current_transaction_id(port))
        return false;
    atomic_store_explicit(&port->busy, false, memory_order_release);
    atomic_store_explicit(&port->completion_pending, false, memory_order_release);
    (void)succeeded;
    return true;
}

bool companion_u5_display_port_complete(companion_u5_display_port_t *port, uint32_t transaction_id,
                                        bool succeeded) {
    if (!companion_u5_display_port_complete_result(port, transaction_id, succeeded)) {
        return false;
    }
    return succeeded;
}

bool companion_u5_display_port_abort(companion_u5_display_port_t *port) {
    if (port == NULL || !atomic_load_explicit(&port->busy, memory_order_acquire) ||
        !atomic_load_explicit(&port->completion_pending, memory_order_acquire)) {
        return false;
    }
    atomic_store_explicit(&port->busy, false, memory_order_release);
    atomic_store_explicit(&port->completion_pending, false, memory_order_release);
    return true;
}
