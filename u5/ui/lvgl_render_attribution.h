#ifndef COMPANION_U5_LVGL_RENDER_ATTRIBUTION_H
#define COMPANION_U5_LVGL_RENDER_ATTRIBUTION_H

#include "lvgl_frame_visibility.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    COMPANION_U5_LVGL_DIRTY_SLOT_FULL = 0U,
    COMPANION_U5_LVGL_DIRTY_SLOT_STATUS_RAIL,
    COMPANION_U5_LVGL_DIRTY_SLOT_FACE,
    COMPANION_U5_LVGL_DIRTY_SLOT_DETAIL,
    COMPANION_U5_LVGL_DIRTY_SLOT_GAME,
    COMPANION_U5_LVGL_DIRTY_SLOT_MENU,
    COMPANION_U5_LVGL_DIRTY_SLOT_COUNT
} companion_u5_lvgl_dirty_slot_t;

typedef struct {
    uint32_t current_page;
    uint32_t current_menu_item;
    uint32_t last_dirty_mask;
    uint32_t view_update_calls;
    uint32_t view_updates_applied;
    uint32_t view_updates_unchanged;
    uint32_t detail_content_updates;
    uint32_t animation_updates;
    uint32_t dirty_events[COMPANION_U5_LVGL_DIRTY_SLOT_COUNT];
    uint32_t flushes_by_page[COMPANION_U5_LVGL_PAGE_COUNT];
    uint32_t flushes_by_dirty[COMPANION_U5_LVGL_DIRTY_SLOT_COUNT];
    uint32_t unattributed_flushes;
} companion_u5_lvgl_render_attribution_snapshot_t;

typedef struct {
    companion_u5_lvgl_render_attribution_snapshot_t counters;
    uint8_t cycle_dirty_mask;
} companion_u5_lvgl_render_attribution_t;

void companion_u5_lvgl_render_attribution_init(companion_u5_lvgl_render_attribution_t *attribution);
void companion_u5_lvgl_render_attribution_begin_cycle(
    companion_u5_lvgl_render_attribution_t *attribution);
void companion_u5_lvgl_render_attribution_record_frame(
    companion_u5_lvgl_render_attribution_t *attribution, companion_u5_lvgl_page_t page,
    companion_u5_lvgl_menu_item_t menu_item, uint8_t dirty_mask);
void companion_u5_lvgl_render_attribution_record_animation(
    companion_u5_lvgl_render_attribution_t *attribution, companion_u5_lvgl_page_t page,
    companion_u5_lvgl_menu_item_t menu_item);
void companion_u5_lvgl_render_attribution_record_flush(
    companion_u5_lvgl_render_attribution_t *attribution, companion_u5_lvgl_page_t page);
void companion_u5_lvgl_render_attribution_snapshot(
    const companion_u5_lvgl_render_attribution_t *attribution,
    companion_u5_lvgl_render_attribution_snapshot_t *snapshot);

#ifdef __cplusplus
}
#endif

#endif
