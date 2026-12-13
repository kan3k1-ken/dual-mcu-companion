#include "lvgl_binding.h"

/* The release bridge is deliberately C-first. LVGL, CubeMX/HAL and the
 * semantic binding all expose C contracts; no C++ runtime is required here.
 * A future vendor C++ driver, if one is actually required, belongs in a
 * separate lvgl_vendor_adapter.cpp with an extern-C wrapper. */
#if defined(COMPANION_LVGL_AVAILABLE) && COMPANION_LVGL_AVAILABLE
bool companion_u5_lvgl_vendor_present(const companion_u5_lvgl_frame_t *frame) {
    (void)frame;
    return false;
}
#endif
