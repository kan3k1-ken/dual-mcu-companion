#ifndef COMPANION_U5_DISPLAY_PORT_H
#define COMPANION_U5_DISPLAY_PORT_H

#include <stdbool.h>
#include <stdint.h>
#include <stdatomic.h>

#ifdef __cplusplus
extern "C" {
#endif

#define COMPANION_U5_DISPLAY_WIDTH 320
#define COMPANION_U5_DISPLAY_HEIGHT 240

typedef struct {
    int16_t x1;
    int16_t y1;
    int16_t x2;
    int16_t y2;
} companion_u5_display_area_t;

typedef bool (*companion_u5_display_start_flush_fn)(void *context,
                                                    const companion_u5_display_area_t *area,
                                                    const uint16_t *pixels, uint32_t byte_count);

typedef struct {
    companion_u5_display_start_flush_fn start_flush;
    void *context;
    atomic_bool busy;
    atomic_bool completion_pending;
    atomic_uint_fast32_t next_transaction_id;
    atomic_uint_fast32_t active_transaction_id;
} companion_u5_display_port_t;

void companion_u5_display_port_init(companion_u5_display_port_t *port,
                                    companion_u5_display_start_flush_fn start_flush, void *context);
bool companion_u5_display_port_flush(companion_u5_display_port_t *port,
                                     const companion_u5_display_area_t *area,
                                     const uint16_t *pixels);
uint32_t companion_u5_display_port_current_transaction_id(const companion_u5_display_port_t *port);
bool companion_u5_display_port_complete(companion_u5_display_port_t *port, uint32_t transaction_id,
                                        bool succeeded);
/* Consumes a matching terminal result and releases transport ownership. The
 * return value describes acceptance of the result, independent of whether
 * the transfer itself succeeded. */
bool companion_u5_display_port_complete_result(companion_u5_display_port_t *port,
                                               uint32_t transaction_id, bool succeeded);
/* Marks the current transaction terminal only after its platform transport has
 * been synchronously stopped.  This is used for lost-DMA-IRQ recovery; it
 * never makes an in-flight region available on its own. */
bool companion_u5_display_port_abort(companion_u5_display_port_t *port);

#ifdef __cplusplus
}
#endif

#endif
