#include "lvgl.h"

void __wrap__lv_draw_mask_cleanup(void);

void __wrap__lv_draw_mask_cleanup(void) {
    /* LVGL 8.3 normally frees every circle at the end of each refresh. Keep
     * its bounded cache alive for the next frame instead. Upstream still owns
     * the radius calculation, saturated aging, reference counts and eviction
     * of unused entries. No additional cache or allocation is introduced.
     *
     * Only the UI owner renders. The descriptors remain LVGL GC roots;
     * lv_deinit clears those roots and resets the target's LVGL memory pool.
     * Bind this hook in both the target and the reference pixel renderer. */
}
