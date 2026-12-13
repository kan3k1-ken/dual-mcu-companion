#include "u5_touch_port.h"

#include "u5_display_port.h"

#include <stddef.h>

void companion_u5_touch_port_init(companion_u5_touch_port_t *port,
                                  companion_u5_touch_rotation_t rotation) {
    if (port != NULL)
        *port = (companion_u5_touch_port_t){.rotation = rotation};
}

bool companion_u5_touch_port_accept(companion_u5_touch_port_t *port,
                                    companion_u5_touch_read_status_t status,
                                    const companion_u5_touch_sample_t *sample) {
    companion_u5_touch_state_t next;
    uint16_t raw_width;
    uint16_t raw_height;
    if (port == NULL || sample == NULL)
        return false;
    if (port->rotation != COMPANION_U5_TOUCH_ROTATION_0 &&
        port->rotation != COMPANION_U5_TOUCH_ROTATION_90)
        return false;
    if (status != COMPANION_U5_TOUCH_READ_CURRENT) {
        if (port->transient_read_failures < COMPANION_U5_TOUCH_MAX_TRANSIENT_READ_FAILURES)
            ++port->transient_read_failures;
        port->candidate_samples = 0U;
        /* A single failed I2C read must not turn a held finger into a false
         * release. A bounded run of failures is treated as a release so LVGL
         * cannot remain stuck in pressed state after controller loss. */
        if (port->transient_read_failures >= COMPANION_U5_TOUCH_MAX_TRANSIENT_READ_FAILURES)
            port->last.pressed = false;
        return false;
    }
    raw_width = port->rotation == COMPANION_U5_TOUCH_ROTATION_90 ? COMPANION_U5_DISPLAY_HEIGHT
                                                                 : COMPANION_U5_DISPLAY_WIDTH;
    raw_height = port->rotation == COMPANION_U5_TOUCH_ROTATION_90 ? COMPANION_U5_DISPLAY_WIDTH
                                                                  : COMPANION_U5_DISPLAY_HEIGHT;
    if (sample->x >= raw_width || sample->y >= raw_height) {
        if (port->transient_read_failures < COMPANION_U5_TOUCH_MAX_TRANSIENT_READ_FAILURES)
            ++port->transient_read_failures;
        port->last.pressed = false;
        return false;
    }
    next = (companion_u5_touch_state_t){.pressed = sample->pressed, .x = sample->x, .y = sample->y};
    if (port->rotation == COMPANION_U5_TOUCH_ROTATION_90) {
        next.x = (uint16_t)(COMPANION_U5_DISPLAY_WIDTH - 1 - sample->y);
        next.y = sample->x;
    }
    if (next.x >= COMPANION_U5_DISPLAY_WIDTH || next.y >= COMPANION_U5_DISPLAY_HEIGHT) {
        if (port->transient_read_failures < COMPANION_U5_TOUCH_MAX_TRANSIENT_READ_FAILURES)
            ++port->transient_read_failures;
        port->last.pressed = false;
        return false;
    }
    port->transient_read_failures = 0U;
    if (next.pressed != port->last.pressed) {
        if (port->candidate_samples == 0U || port->candidate_pressed != next.pressed) {
            port->candidate_pressed = next.pressed;
            port->candidate_samples = 1U;
        } else {
            ++port->candidate_samples;
        }
        /* Keep the latest plausible point available while a press is being
         * debounced; LVGL still receives release until the state stabilizes. */
        port->last.x = next.x;
        port->last.y = next.y;
        if (port->candidate_samples >= COMPANION_U5_TOUCH_DEBOUNCE_SAMPLES) {
            port->last.pressed = next.pressed;
            port->candidate_samples = 0U;
        }
        return true;
    }
    port->candidate_samples = 0U;
    port->candidate_pressed = next.pressed;
    if (next.pressed) {
        /* Fixed-point 3:1 low-pass filter: suppress controller jitter without
         * heap use or a second buffering path. */
        port->last.x = (uint16_t)(((uint32_t)port->last.x * 3U + next.x + 2U) / 4U);
        port->last.y = (uint16_t)(((uint32_t)port->last.y * 3U + next.y + 2U) / 4U);
    }
    return true;
}

bool companion_u5_touch_port_read(const companion_u5_touch_port_t *port,
                                  companion_u5_touch_state_t *state) {
    if (port == NULL || state == NULL)
        return false;
    *state = port->last;
    return true;
}
