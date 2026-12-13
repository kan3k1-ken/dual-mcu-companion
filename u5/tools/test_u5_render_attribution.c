#include "lvgl_render_attribution.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

static int require(bool condition, const char *message) {
    if (!condition) {
        (void)fprintf(stderr, "FAIL: %s\n", message);
        return 1;
    }
    return 0;
}

int main(void) {
    companion_u5_lvgl_render_attribution_t attribution;
    companion_u5_lvgl_render_attribution_snapshot_t snapshot;

    companion_u5_lvgl_render_attribution_init(&attribution);
    companion_u5_lvgl_render_attribution_begin_cycle(&attribution);
    companion_u5_lvgl_render_attribution_record_frame(&attribution, COMPANION_U5_LVGL_PAGE_DETAIL,
                                                      COMPANION_U5_LVGL_MENU_STATUS,
                                                      COMPANION_U5_LVGL_DIRTY_DETAIL);
    companion_u5_lvgl_render_attribution_record_flush(&attribution, COMPANION_U5_LVGL_PAGE_DETAIL);
    companion_u5_lvgl_render_attribution_record_flush(&attribution, COMPANION_U5_LVGL_PAGE_DETAIL);
    companion_u5_lvgl_render_attribution_snapshot(&attribution, &snapshot);

    if (require(snapshot.current_page == COMPANION_U5_LVGL_PAGE_DETAIL,
                "current page is retained") ||
        require(snapshot.current_menu_item == COMPANION_U5_LVGL_MENU_STATUS,
                "selected detail item is retained") ||
        require(snapshot.last_dirty_mask == COMPANION_U5_LVGL_DIRTY_DETAIL,
                "last dirty mask is retained") ||
        require(snapshot.view_update_calls == 1U && snapshot.view_updates_applied == 1U,
                "applied view update is counted") ||
        require(snapshot.detail_content_updates == 1U, "detail content update is counted") ||
        require(snapshot.flushes_by_page[COMPANION_U5_LVGL_PAGE_DETAIL] == 2U,
                "detail-page flushes are counted") ||
        require(snapshot.flushes_by_dirty[COMPANION_U5_LVGL_DIRTY_SLOT_DETAIL] == 2U,
                "detail-dirty flushes are counted")) {
        return 1;
    }

    companion_u5_lvgl_render_attribution_begin_cycle(&attribution);
    companion_u5_lvgl_render_attribution_record_frame(&attribution, COMPANION_U5_LVGL_PAGE_DETAIL,
                                                      COMPANION_U5_LVGL_MENU_STATUS,
                                                      COMPANION_U5_LVGL_DIRTY_NONE);
    companion_u5_lvgl_render_attribution_record_flush(&attribution, COMPANION_U5_LVGL_PAGE_DETAIL);
    companion_u5_lvgl_render_attribution_snapshot(&attribution, &snapshot);
    if (require(snapshot.view_update_calls == 2U && snapshot.view_updates_unchanged == 1U,
                "unchanged view updates are separated") ||
        require(snapshot.unattributed_flushes == 1U,
                "flushes without a view invalidation remain visible")) {
        return 1;
    }

    companion_u5_lvgl_render_attribution_begin_cycle(&attribution);
    companion_u5_lvgl_render_attribution_record_frame(
        &attribution, COMPANION_U5_LVGL_PAGE_FACE, COMPANION_U5_LVGL_MENU_STATUS,
        COMPANION_U5_LVGL_DIRTY_STATUS_RAIL | COMPANION_U5_LVGL_DIRTY_FACE);
    companion_u5_lvgl_render_attribution_record_animation(&attribution, COMPANION_U5_LVGL_PAGE_FACE,
                                                          COMPANION_U5_LVGL_MENU_STATUS);
    companion_u5_lvgl_render_attribution_record_flush(&attribution, COMPANION_U5_LVGL_PAGE_FACE);
    companion_u5_lvgl_render_attribution_snapshot(&attribution, &snapshot);
    if (require(snapshot.animation_updates == 1U, "animation invalidation is counted") ||
        require(snapshot.flushes_by_dirty[COMPANION_U5_LVGL_DIRTY_SLOT_STATUS_RAIL] == 1U,
                "composite status dirty is attributed") ||
        require(snapshot.flushes_by_dirty[COMPANION_U5_LVGL_DIRTY_SLOT_FACE] == 1U,
                "composite face dirty is attributed")) {
        return 1;
    }

    return 0;
}
