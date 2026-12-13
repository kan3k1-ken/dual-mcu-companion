#include "lvgl_render_attribution.h"

#include <limits.h>
#include <stddef.h>

static void increment_saturated(uint32_t *value) {
    if (value != NULL && *value != UINT32_MAX)
        ++(*value);
}

static void record_dirty_slots(uint32_t slots[COMPANION_U5_LVGL_DIRTY_SLOT_COUNT],
                               uint8_t dirty_mask) {
    static const uint8_t masks[COMPANION_U5_LVGL_DIRTY_SLOT_COUNT] = {
        COMPANION_U5_LVGL_DIRTY_FULL, COMPANION_U5_LVGL_DIRTY_STATUS_RAIL,
        COMPANION_U5_LVGL_DIRTY_FACE, COMPANION_U5_LVGL_DIRTY_DETAIL,
        COMPANION_U5_LVGL_DIRTY_GAME, COMPANION_U5_LVGL_DIRTY_MENU,
    };
    for (uint32_t slot = 0U; slot < COMPANION_U5_LVGL_DIRTY_SLOT_COUNT; ++slot) {
        if ((dirty_mask & masks[slot]) != 0U)
            increment_saturated(&slots[slot]);
    }
}

void companion_u5_lvgl_render_attribution_init(
    companion_u5_lvgl_render_attribution_t *attribution) {
    if (attribution == NULL)
        return;
    *attribution = (companion_u5_lvgl_render_attribution_t){0};
    attribution->counters.current_page = COMPANION_U5_LVGL_PAGE_COUNT;
    attribution->counters.current_menu_item = COMPANION_U5_LVGL_MENU_COUNT;
}

void companion_u5_lvgl_render_attribution_begin_cycle(
    companion_u5_lvgl_render_attribution_t *attribution) {
    if (attribution != NULL)
        attribution->cycle_dirty_mask = COMPANION_U5_LVGL_DIRTY_NONE;
}

void companion_u5_lvgl_render_attribution_record_frame(
    companion_u5_lvgl_render_attribution_t *attribution, companion_u5_lvgl_page_t page,
    companion_u5_lvgl_menu_item_t menu_item, uint8_t dirty_mask) {
    if (attribution == NULL)
        return;
    attribution->counters.current_page = (uint32_t)page;
    attribution->counters.current_menu_item = (uint32_t)menu_item;
    attribution->counters.last_dirty_mask = dirty_mask;
    increment_saturated(&attribution->counters.view_update_calls);
    if (dirty_mask == COMPANION_U5_LVGL_DIRTY_NONE) {
        increment_saturated(&attribution->counters.view_updates_unchanged);
        return;
    }
    increment_saturated(&attribution->counters.view_updates_applied);
    if ((dirty_mask & COMPANION_U5_LVGL_DIRTY_DETAIL) != 0U)
        increment_saturated(&attribution->counters.detail_content_updates);
    record_dirty_slots(attribution->counters.dirty_events, dirty_mask);
    attribution->cycle_dirty_mask |= dirty_mask;
}

void companion_u5_lvgl_render_attribution_record_animation(
    companion_u5_lvgl_render_attribution_t *attribution, companion_u5_lvgl_page_t page,
    companion_u5_lvgl_menu_item_t menu_item) {
    if (attribution == NULL)
        return;
    attribution->counters.current_page = (uint32_t)page;
    attribution->counters.current_menu_item = (uint32_t)menu_item;
    attribution->counters.last_dirty_mask = COMPANION_U5_LVGL_DIRTY_FACE;
    increment_saturated(&attribution->counters.animation_updates);
    record_dirty_slots(attribution->counters.dirty_events, COMPANION_U5_LVGL_DIRTY_FACE);
    attribution->cycle_dirty_mask |= COMPANION_U5_LVGL_DIRTY_FACE;
}

void companion_u5_lvgl_render_attribution_record_flush(
    companion_u5_lvgl_render_attribution_t *attribution, companion_u5_lvgl_page_t page) {
    if (attribution == NULL)
        return;
    if ((uint32_t)page < COMPANION_U5_LVGL_PAGE_COUNT)
        increment_saturated(&attribution->counters.flushes_by_page[(uint32_t)page]);
    if (attribution->cycle_dirty_mask == COMPANION_U5_LVGL_DIRTY_NONE ||
        (uint32_t)page >= COMPANION_U5_LVGL_PAGE_COUNT) {
        increment_saturated(&attribution->counters.unattributed_flushes);
        return;
    }
    record_dirty_slots(attribution->counters.flushes_by_dirty, attribution->cycle_dirty_mask);
}

void companion_u5_lvgl_render_attribution_snapshot(
    const companion_u5_lvgl_render_attribution_t *attribution,
    companion_u5_lvgl_render_attribution_snapshot_t *snapshot) {
    if (snapshot == NULL)
        return;
    if (attribution == NULL) {
        *snapshot = (companion_u5_lvgl_render_attribution_snapshot_t){0};
        snapshot->current_page = COMPANION_U5_LVGL_PAGE_COUNT;
        snapshot->current_menu_item = COMPANION_U5_LVGL_MENU_COUNT;
        return;
    }
    *snapshot = attribution->counters;
}
