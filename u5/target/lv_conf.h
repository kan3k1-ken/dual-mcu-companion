#ifndef LV_CONF_H
#define LV_CONF_H

/* Product-owned LVGL 8.3 configuration.  This target starts with the
 * upstream defaults and explicitly chooses RGB565 for the reviewed 320x240
 * LCD.  Peripheral timing, DMA and panel protocol remain in the board port. */
#define LV_COLOR_DEPTH 16
/* Pixel DMA uses SPI 16-bit MSB-first frames with half-word transfers.  The
 * peripheral emits each RGB565 value in wire order, so LVGL must not apply a
 * second byte swap here. */
#define LV_COLOR_16_SWAP 0
#define LV_FONT_SIMSUN_16_CJK 1
#define LV_FONT_MONTSERRAT_8 1
#define LV_FONT_MONTSERRAT_12 1
#define LV_FONT_MONTSERRAT_14 1
#define LV_FONT_MONTSERRAT_16 1
/* The target creates the complete face, PIN, carousel, detail and game
 * object graph before the scheduler starts.  The PC simulator uses its host
 * allocator, so the target must reserve the equivalent LVGL pool explicitly. */
#define LV_MEM_SIZE (128U * 1024U)
/* LVGL 8.3 otherwise recalculates each eye's identical shadow corner for
 * every clipped redraw.  Its single fixed cache preserves the exact mask;
 * 64^2 bytes fit every eye's shadow_width + clamped radius with the upstream
 * strict '<' cache-fit check.  This adds 4096 static bytes, not a new pool. */
#define LV_SHADOW_CACHE_SIZE 64
/* The accepted face animation uses 16 distinct rounded-mask radii.  The
 * upstream four-entry cache repeatedly frees and regenerates those masks.
 * Keep its existing algorithms and 128-KiB pool, but retain the measured
 * working set after warm-up; other radii still use normal bounded eviction. */
#define LV_CIRCLE_CACHE_SIZE 16
#define LV_USE_LOG 0
#define LV_USE_FS_STDIO 0
#define LV_USE_FS_POSIX 0
#define LV_USE_FS_WIN32 0
#define LV_USE_FS_FATFS 0
#define LV_BUILD_EXAMPLES 0
#define LV_USE_DEMO_WIDGETS 0
#define LV_USE_DEMO_KEYPAD_AND_ENCODER 0
#define LV_USE_DEMO_BENCHMARK 0
#define LV_USE_DEMO_STRESS 0
#define LV_USE_DEMO_MUSIC 0

#endif
