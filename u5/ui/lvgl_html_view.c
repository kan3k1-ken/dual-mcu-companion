#include "lvgl_target_view.h"
#include "lvgl_game_view_model.h"
#include "lvgl_frame_visibility.h"
#include "lvgl_color_tokens.h"
#include "lvgl_face_backdrop.h"

#include "lvgl.h"

#include <stddef.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>

extern const lv_font_t lv_font_simsun_16_cjk;
extern const lv_font_t lv_font_simsun_settings_16;

#define W 320
#define H 240
#define C_BG COMPANION_U5_UI_COLOR_BACKGROUND
#define C_TEXT COMPANION_U5_UI_COLOR_TEXT
#define C_MUTED COMPANION_U5_UI_COLOR_MUTED
#define C_BLUE COMPANION_U5_UI_COLOR_ACCENT
#define C_GREEN COMPANION_U5_UI_COLOR_SUCCESS
#define C_ORANGE COMPANION_U5_UI_COLOR_WARNING
#define C_PINK COMPANION_U5_UI_COLOR_ALERT
#define C_VIOLET COMPANION_U5_UI_COLOR_SECONDARY
#define C_CYAN COMPANION_U5_UI_COLOR_INFO
#define MENU_COUNT COMPANION_U5_LVGL_MENU_COUNT
#define GAME_COUNT 1U

static lv_obj_t *o(void *p) { return (lv_obj_t *)p; }
static lv_color_t col(uint32_t value) { return lv_color_hex(value); }
static void snake_board_draw_cb(lv_event_t *event);

static void compact(lv_obj_t *label) {
    if (label != NULL)
        lv_obj_set_style_text_font(label, &lv_font_montserrat_8, LV_PART_MAIN);
}

static void regular(lv_obj_t *label) {
    if (label != NULL)
        lv_obj_set_style_text_font(label, &lv_font_montserrat_12, LV_PART_MAIN);
}

static void heading(lv_obj_t *label) {
    if (label != NULL)
        lv_obj_set_style_text_font(label, &lv_font_montserrat_14, LV_PART_MAIN);
}

static void panel(lv_obj_t *p, uint32_t bg, lv_coord_t radius, uint32_t border, lv_coord_t bw) {
    lv_obj_set_style_bg_color(p, col(bg), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(p, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(p, radius, LV_PART_MAIN);
    lv_obj_set_style_border_color(p, col(border), LV_PART_MAIN);
    lv_obj_set_style_border_width(p, bw, LV_PART_MAIN);
    /* The approved reference uses absolute coordinates inside each surface. LVGL
     * containers otherwise contribute the theme's default 4px content pad,
     * which shifts every child and breaks pixel parity. */
    lv_obj_set_style_pad_all(p, 0, LV_PART_MAIN);
    lv_obj_clear_flag(p, LV_OBJ_FLAG_SCROLLABLE);
}

static void gradient_surface(lv_obj_t *surface, uint32_t top, uint32_t bottom, lv_coord_t radius) {
    if (surface == NULL)
        return;
    lv_obj_set_style_bg_color(surface, col(top), LV_PART_MAIN);
    lv_obj_set_style_bg_grad_color(surface, col(bottom), LV_PART_MAIN);
    lv_obj_set_style_bg_grad_dir(surface, LV_GRAD_DIR_VER, LV_PART_MAIN);
    lv_obj_set_style_radius(surface, radius, LV_PART_MAIN);
}

static void screen_background(lv_obj_t *screen, companion_u5_lvgl_page_t page) {
    (void)page;
    /* The root canvas stays black at the corners. Page-specific blue-black
     * atmosphere is provided by the independent background surface below. */
    lv_obj_set_style_bg_color(screen, col(C_BG), LV_PART_MAIN);
    lv_obj_set_style_bg_grad_color(screen, col(C_BG), LV_PART_MAIN);
    lv_obj_set_style_bg_grad_dir(screen, LV_GRAD_DIR_VER, LV_PART_MAIN);
}

static lv_obj_t *text(lv_obj_t *parent, const char *value, lv_coord_t width, lv_color_t color) {
    lv_obj_t *label = lv_label_create(parent);
    if (label == NULL)
        return NULL;
    lv_label_set_text(label, value);
    lv_obj_set_width(label, width);
    lv_label_set_long_mode(label, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_color(label, color, LV_PART_MAIN);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(label, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_pad_all(label, 0, LV_PART_MAIN);
    return label;
}

static void hide(lv_obj_t *p, bool hidden) {
    if (p == NULL)
        return;
    if (hidden)
        lv_obj_add_flag(p, LV_OBJ_FLAG_HIDDEN);
    else
        lv_obj_clear_flag(p, LV_OBJ_FLAG_HIDDEN);
}

static void label_set_text_if_changed(lv_obj_t *label, const char *value) {
    const char *current;
    if (label == NULL || value == NULL)
        return;
    current = lv_label_get_text(label);
    if (current == NULL || strcmp(current, value) != 0)
        lv_label_set_text(label, value);
}

static void draw_line(lv_draw_ctx_t *ctx, lv_color_t color, lv_coord_t width, lv_coord_t x1,
                      lv_coord_t y1, lv_coord_t x2, lv_coord_t y2) {
    lv_draw_line_dsc_t line;
    lv_point_t a = {x1, y1};
    lv_point_t b = {x2, y2};
    lv_draw_line_dsc_init(&line);
    line.color = color;
    line.width = width;
    line.round_start = 1;
    line.round_end = 1;
    lv_draw_line(ctx, &line, &a, &b);
}

static void draw_dot(lv_draw_ctx_t *ctx, lv_color_t color, lv_coord_t x, lv_coord_t y,
                     lv_coord_t radius) {
    lv_draw_rect_dsc_t rect;
    lv_area_t area = {x - radius, y - radius, x + radius, y + radius};
    lv_draw_rect_dsc_init(&rect);
    rect.bg_color = color;
    rect.bg_opa = LV_OPA_COVER;
    rect.radius = LV_RADIUS_CIRCLE;
    lv_draw_rect(ctx, &rect, &area);
}

static lv_coord_t icon_x(const lv_area_t *area, lv_coord_t px, lv_coord_t scale) {
    lv_coord_t cx = (area->x1 + area->x2) / 2;
    return cx - (32 * scale) / 100 + (px * scale) / 100;
}

static lv_coord_t icon_y(const lv_area_t *area, lv_coord_t py, lv_coord_t scale) {
    lv_coord_t cy = (area->y1 + area->y2) / 2;
    return cy - (27 * scale) / 100 + (py * scale) / 100;
}

static void draw_icon_circle(lv_draw_ctx_t *ctx, lv_color_t color, lv_coord_t x, lv_coord_t y,
                             lv_coord_t radius, lv_coord_t width) {
    lv_draw_rect_dsc_t ring;
    lv_area_t box = {x - radius, y - radius, x + radius, y + radius};
    lv_draw_rect_dsc_init(&ring);
    ring.bg_opa = LV_OPA_TRANSP;
    ring.border_color = color;
    ring.border_width = width;
    ring.radius = LV_RADIUS_CIRCLE;
    lv_draw_rect(ctx, &ring, &box);
}

static void draw_card_summary(lv_draw_ctx_t *ctx, const lv_area_t *area, uintptr_t kind) {
    static const char *const summaries[] = {"SENSOR DATA", "U5  READY", "S3  ESP-12F",
                                            "LOCAL ONLY",  "SAFE MODE", "SNAKE  BOX  TETRIS",
                                            "EN  ZH"};
    if (ctx == NULL || area == NULL || kind < 1U || kind > 7U)
        return;
    if (kind == 6U && area->x2 - area->x1 + 1 >= 70) {
        static const char *const games_summary[] = {
            " # # # # # # # #   #          ##   #              #  #      #  ## # # #         ",
            "  #    #     #          # #     ##     # #        #  #      #  #  # #  #        ",
            "   #   #     #     #    #     #  #                #  #      #  # ##     #       ",
            "   #   #     #   #                   ##   #       #  #      #  ## # #           "};
        lv_draw_rect_dsc_t pixel;
        lv_draw_rect_dsc_init(&pixel);
        pixel.bg_color = col(COMPANION_U5_UI_COLOR_SOFT_PINK);
        pixel.bg_opa = LV_OPA_COVER;
        for (unsigned row = 0U; row < 4U; row++) {
            for (unsigned column = 0U; games_summary[row][column] != '\0'; column++) {
                if (games_summary[row][column] == '#') {
                    lv_area_t p = {
                        area->x1 + 2 + (lv_coord_t)column, area->y2 - 7 + (lv_coord_t)row,
                        area->x1 + 2 + (lv_coord_t)column, area->y2 - 7 + (lv_coord_t)row};
                    lv_draw_rect(ctx, &pixel, &p);
                }
            }
        }
        return;
    }
    lv_draw_label_dsc_t label;
    lv_draw_label_dsc_init(&label);
    label.font = &lv_font_montserrat_8;
    label.color = col(kind == 1U   ? COMPANION_U5_UI_COLOR_SOFT_GREEN
                      : kind == 2U ? COMPANION_U5_UI_COLOR_SOFT_CYAN
                      : kind == 3U ? COMPANION_U5_UI_COLOR_SOFT_BLUE
                      : kind == 4U ? COMPANION_U5_UI_COLOR_SOFT_VIOLET
                      : kind == 5U ? COMPANION_U5_UI_COLOR_SOFT_ORANGE
                      : kind == 6U ? COMPANION_U5_UI_COLOR_SOFT_PINK
                                   : COMPANION_U5_UI_COLOR_SOFT_TEXT);
    lv_area_t text_area = {area->x1 + 6, area->y2 - 13, area->x2 - 4, area->y2};
    lv_draw_label(ctx, &label, &text_area, summaries[kind - 1U], NULL);
}

static void card_graphic_draw_cb(lv_event_t *event) {
    lv_obj_t *obj = lv_event_get_target(event);
    lv_draw_ctx_t *ctx = lv_event_get_draw_ctx(event);
    uintptr_t kind = (uintptr_t)lv_event_get_user_data(event);
    lv_area_t area;
    lv_obj_get_coords(obj, &area);
    if (ctx == NULL)
        return;
    lv_coord_t cx = (area.x1 + area.x2) / 2;
    lv_coord_t cy = (area.y1 + area.y2) / 2;
    lv_coord_t scale = area.x2 - area.x1 + 1 >= 70 ? 100 : 74;
    lv_color_t color = col(kind == 1U   ? C_GREEN
                           : kind == 2U ? C_CYAN
                           : kind == 3U ? C_BLUE
                           : kind == 4U ? C_VIOLET
                           : kind == 5U ? C_ORANGE
                                        : C_PINK);
    if (kind == 1U) {
        if (scale >= 100) {
            lv_draw_rect_dsc_t glow;
            lv_area_t glow_box = {icon_x(&area, 32, scale) - (24 * scale) / 100,
                                  icon_y(&area, 27, scale) - (24 * scale) / 100,
                                  icon_x(&area, 32, scale) + (24 * scale) / 100,
                                  icon_y(&area, 27, scale) + (24 * scale) / 100};
            lv_draw_rect_dsc_init(&glow);
            glow.bg_opa = LV_OPA_TRANSP;
            glow.border_color = color;
            glow.border_opa = LV_OPA_20;
            glow.border_width = (5 * scale) / 100;
            glow.radius = LV_RADIUS_CIRCLE;
            lv_draw_rect(ctx, &glow, &glow_box);
        }
        draw_icon_circle(ctx, color, icon_x(&area, 32, scale), icon_y(&area, 27, scale),
                         (18 * scale) / 100, 2);
        draw_icon_circle(ctx, color, icon_x(&area, 32, scale), icon_y(&area, 27, scale),
                         (9 * scale) / 100, 2);
        draw_line(ctx, color, (2 * scale) / 100, icon_x(&area, 32, scale), icon_y(&area, 7, scale),
                  icon_x(&area, 32, scale), icon_y(&area, 13, scale));
        draw_line(ctx, color, (2 * scale) / 100, icon_x(&area, 32, scale), icon_y(&area, 41, scale),
                  icon_x(&area, 32, scale), icon_y(&area, 47, scale));
        draw_line(ctx, color, (2 * scale) / 100, icon_x(&area, 12, scale), icon_y(&area, 27, scale),
                  icon_x(&area, 18, scale), icon_y(&area, 27, scale));
        draw_line(ctx, color, (2 * scale) / 100, icon_x(&area, 46, scale), icon_y(&area, 27, scale),
                  icon_x(&area, 52, scale), icon_y(&area, 27, scale));
        draw_dot(ctx, color, icon_x(&area, 32, scale), icon_y(&area, 27, scale), (3 * scale) / 100);
    } else if (kind == 2U) {
        lv_draw_rect_dsc_t body;
        lv_area_t box = {icon_x(&area, 20, scale), icon_y(&area, 4, scale),
                         icon_x(&area, 44, scale), icon_y(&area, 50, scale)};
        lv_draw_rect_dsc_init(&body);
        body.bg_opa = LV_OPA_TRANSP;
        body.border_color = color;
        body.border_width = (2 * scale) / 100;
        body.radius = (7 * scale) / 100;
        lv_draw_rect(ctx, &body, &box);
        draw_line(ctx, color, (2 * scale) / 100, icon_x(&area, 26, scale), icon_y(&area, 10, scale),
                  icon_x(&area, 38, scale), icon_y(&area, 10, scale));
        draw_line(ctx, color, (2 * scale) / 100, icon_x(&area, 27, scale), icon_y(&area, 40, scale),
                  icon_x(&area, 37, scale), icon_y(&area, 40, scale));
        draw_icon_circle(ctx, color, icon_x(&area, 32, scale), icon_y(&area, 27, scale),
                         (7 * scale) / 100, (2 * scale) / 100);
        draw_line(ctx, color, (2 * scale) / 100, icon_x(&area, 32, scale), icon_y(&area, 22, scale),
                  icon_x(&area, 32, scale), icon_y(&area, 27, scale));
        draw_line(ctx, color, (2 * scale) / 100, icon_x(&area, 32, scale), icon_y(&area, 27, scale),
                  icon_x(&area, 35, scale), icon_y(&area, 29, scale));
    } else if (kind == 3U) {
        draw_dot(ctx, color, icon_x(&area, 14, scale), icon_y(&area, 14, scale), (5 * scale) / 100);
        draw_dot(ctx, color, icon_x(&area, 50, scale), icon_y(&area, 16, scale), (5 * scale) / 100);
        draw_dot(ctx, color, icon_x(&area, 32, scale), icon_y(&area, 42, scale), (5 * scale) / 100);
        draw_line(ctx, color, (2 * scale) / 100, icon_x(&area, 18, scale), icon_y(&area, 16, scale),
                  icon_x(&area, 46, scale), icon_y(&area, 16, scale));
        draw_line(ctx, color, (2 * scale) / 100, icon_x(&area, 17, scale), icon_y(&area, 18, scale),
                  icon_x(&area, 28, scale), icon_y(&area, 38, scale));
        draw_line(ctx, color, (2 * scale) / 100, icon_x(&area, 47, scale), icon_y(&area, 20, scale),
                  icon_x(&area, 36, scale), icon_y(&area, 38, scale));
    } else if (kind == 4U) {
        lv_draw_rect_dsc_t shield;
        lv_area_t box = {cx - 17, cy - 23, cx + 17, cy + 23};
        lv_draw_rect_dsc_init(&shield);
        shield.bg_color = col(COMPANION_U5_UI_COLOR_SHIELD);
        shield.bg_opa = LV_OPA_COVER;
        shield.border_color = color;
        shield.border_width = 2;
        shield.radius = 9;
        lv_draw_rect(ctx, &shield, &box);
        draw_line(ctx, color, 2, cx - 7, cy + 1, cx + 7, cy + 1);
        draw_line(ctx, color, 2, cx - 7, cy + 1, cx - 7, cy - 7);
        draw_line(ctx, color, 2, cx + 7, cy + 1, cx + 7, cy - 7);
    } else if (kind == 5U) {
        for (lv_coord_t row = -1; row <= 1; row++) {
            draw_line(ctx, color, 2, cx - 25, cy + row * 12, cx + 25, cy + row * 12);
        }
        draw_dot(ctx, color, cx - 8, cy - 12, 5);
        draw_dot(ctx, color, cx + 12, cy, 5);
        draw_dot(ctx, color, cx - 3, cy + 12, 5);
    } else if (kind == 6U) {
        const bool selected_graphic = scale >= 100;
        const lv_coord_t rx = selected_graphic ? 23 : 18;
        const lv_coord_t ry = selected_graphic ? 12 : 10;
        const lv_coord_t stroke = selected_graphic ? 2 : 1;
        lv_draw_rect_dsc_t pad;
        lv_area_t box = {cx - rx, cy - ry, cx + rx, cy + ry};
        lv_draw_rect_dsc_init(&pad);
        pad.bg_opa = LV_OPA_TRANSP;
        pad.border_color = color;
        pad.border_width = stroke;
        pad.radius = selected_graphic ? 13 : 10;
        lv_draw_rect(ctx, &pad, &box);
        draw_line(ctx, color, stroke, cx - rx, cy + 4, cx - (rx - 7), cy + ry);
        draw_line(ctx, color, stroke, cx + rx, cy + 4, cx + (rx - 7), cy + ry);
        draw_line(ctx, color, stroke, cx - (selected_graphic ? 17 : 13), cy - 1,
                  cx - (selected_graphic ? 17 : 13), cy + (selected_graphic ? 9 : 7));
        draw_line(ctx, color, stroke, cx - (selected_graphic ? 22 : 17), cy + 4,
                  cx - (selected_graphic ? 12 : 8), cy + 4);
        draw_dot(ctx, color, cx + (selected_graphic ? 14 : 11), cy - (selected_graphic ? 5 : 4),
                 selected_graphic ? 3 : 2);
        draw_dot(ctx, color, cx + (selected_graphic ? 21 : 16), cy + 4, selected_graphic ? 3 : 2);
    } else {
        /* Settings uses a gear silhouette so it cannot be confused with the
         * Games controller icon when adjacent cards share the carousel. */
        const lv_coord_t radius = scale >= 100 ? 18 : 14;
        const lv_coord_t tooth = scale >= 100 ? 24 : 19;
        draw_icon_circle(ctx, color, cx, cy, radius, scale >= 100 ? 3 : 2);
        draw_icon_circle(ctx, color, cx, cy, scale >= 100 ? 7 : 5, scale >= 100 ? 3 : 2);
        for (unsigned spoke = 0U; spoke < 8U; spoke++) {
            const lv_coord_t dx = (spoke % 2U == 0U) ? tooth : (tooth * 3) / 4;
            const lv_coord_t dy = (spoke % 2U == 0U) ? 0 : (tooth * 3) / 4;
            if (spoke == 0U || spoke == 4U)
                draw_line(ctx, color, scale >= 100 ? 3 : 2, cx - dx, cy + dy, cx + dx, cy + dy);
            else if (spoke == 2U || spoke == 6U)
                draw_line(ctx, color, scale >= 100 ? 3 : 2, cx + dy, cy - dx, cx + dy, cy + dx);
        }
        draw_line(ctx, color, scale >= 100 ? 3 : 2, cx - 15, cy - 15, cx + 15, cy + 15);
        draw_line(ctx, color, scale >= 100 ? 3 : 2, cx - 15, cy + 15, cx + 15, cy - 15);
    }
    if (area.x2 - area.x1 + 1 >= 70)
        draw_card_summary(ctx, &area, kind);
}

static void mouth_draw_cb(lv_event_t *event) {
    lv_obj_t *obj = lv_event_get_target(event);
    lv_draw_ctx_t *ctx = lv_event_get_draw_ctx(event);
    const companion_u5_lvgl_target_view_t *view = lv_event_get_user_data(event);
    lv_area_t area;
    if (ctx == NULL)
        return;
    lv_obj_get_coords(obj, &area);
    lv_draw_arc_dsc_t arc;
    lv_draw_arc_dsc_init(&arc);
    arc.color = col(C_BLUE);
    arc.width = 4;
    arc.rounded = true;
    lv_point_t center = {(area.x1 + area.x2) / 2 + 1, area.y1};
    companion_u5_lvgl_face_pose_t pose =
        view == NULL ? COMPANION_U5_LVGL_FACE_NEUTRAL : view->face_pose;
    uint16_t start = 35U;
    uint16_t end = 145U;
    if (pose == COMPANION_U5_LVGL_FACE_HAPPY) {
        start = 20U;
        end = 160U;
    } else if (pose == COMPANION_U5_LVGL_FACE_CONCERNED) {
        start = 200U;
        end = 340U;
        center.y = area.y2;
    }
    lv_draw_arc(ctx, &arc, &center, 25, start, end);
}

static void screen_frame_draw_cb(lv_event_t *event) {
    lv_draw_ctx_t *ctx = lv_event_get_draw_ctx(event);
    lv_obj_t *obj = lv_event_get_target(event);
    lv_area_t area;
    if (ctx == NULL || obj == NULL)
        return;
    lv_obj_get_coords(obj, &area);
    lv_draw_rect_dsc_t frame;
    lv_draw_rect_dsc_init(&frame);
    frame.bg_opa = LV_OPA_TRANSP;
    frame.border_color = col(COMPANION_U5_UI_COLOR_BORDER);
    frame.border_width = 2;
    frame.radius = 28;
    lv_draw_rect(ctx, &frame, &area);
}

static void game_tile_draw_cb(lv_event_t *event) {
    lv_obj_t *obj = lv_event_get_target(event);
    lv_draw_ctx_t *ctx = lv_event_get_draw_ctx(event);
    uintptr_t kind = (uintptr_t)lv_event_get_user_data(event);
    lv_area_t area;
    if (ctx == NULL)
        return;
    lv_obj_get_coords(obj, &area);
    lv_color_t pink = col(C_PINK);
    lv_coord_t cx = (area.x1 + area.x2) / 2;
    lv_coord_t cy = (area.y1 + area.y2) / 2;
    if (kind == 10U || kind == 11U) {
        /* Keep deterministic compact masks; the target font cannot be used
         * safely from this draw context because its CJK fallback renders a
         * tofu box and ignores the centered glyph area. */
        static const char *const snake_glyph[] = {
            "    #       #     ", "    #   ########  ", " ################ ", " #  # ###       # ",
            " #  # # #       # ", " #  # #   #       ", " #  # #   #    #  ", " ######   #  ##   ",
            " ######   ####    ", " #  #     ##      ", "    # #   #       ", "    # #   #     # ",
            "  ######  #     # ", " #######  #     # ", "          ####### ", "                  "};
        static const char *const box_glyph[] = {
            "   #####  ######  ", "  ############### ", " ##  #   #  ##    ", " #   #  #    #    ",
            "    #    #######  ", "    #    #######  ", " #########     #  ", "    #    #######  ",
            "   ###   #######  ", "   ####  #     #  ", "  ### ##########  ", " ## #  # #######  ",
            " #  #    #     #  ", "    #    #######  ", "    #    #######  ", "    #    #     #  "};
        const char *const *glyph = kind == 10U ? snake_glyph : box_glyph;
        for (unsigned row = 0U; row < 16U; row++) {
            for (unsigned column = 0U; glyph[row][column] != '\0'; column++) {
                if (glyph[row][column] == '#') {
                    lv_draw_rect_dsc_t pixel;
                    lv_area_t p = {cx - 9 + (lv_coord_t)column, cy - 7 + (lv_coord_t)row,
                                   cx - 9 + (lv_coord_t)column, cy - 7 + (lv_coord_t)row};
                    lv_draw_rect_dsc_init(&pixel);
                    pixel.bg_color = pink;
                    pixel.bg_opa = LV_OPA_COVER;
                    lv_draw_rect(ctx, &pixel, &p);
                }
            }
        }
    } else if (kind == 12U) {
        /* The Tetris glyph is a compact 5x5 grid occupying 14x15 px. */
        static const lv_coord_t grid_x[] = {-6, -3, 1, 5, 7};
        static const lv_coord_t grid_y[] = {-6, -2, 1, 5, 8};
        for (unsigned i = 0U; i < 5U; i++) {
            draw_line(ctx, pink, 1, cx + grid_x[i], cy - 6, cx + grid_x[i], cy + 8);
            draw_line(ctx, pink, 1, cx - 6, cy + grid_y[i], cx + 7, cy + grid_y[i]);
        }
    } else {
        /* The Tetris glyph is a light 4x4 grid, not a solid tile block. */
        for (lv_coord_t i = -2; i <= 2; i++) {
            draw_line(ctx, pink, 1, cx - 9 + i * 6, cy - 9, cx - 9 + i * 6, cy + 9);
            draw_line(ctx, pink, 1, cx - 9, cy - 9 + i * 6, cx + 9, cy - 9 + i * 6);
        }
    }
}

static void battery_draw_cb(lv_event_t *event) {
    lv_obj_t *obj = lv_event_get_target(event);
    lv_draw_ctx_t *ctx = lv_event_get_draw_ctx(event);
    lv_area_t area;
    lv_draw_rect_dsc_t d;
    /* cppcheck-suppress constVariablePointer -- LVGL returns mutable user data. */
    companion_u5_lvgl_target_view_t *view = lv_event_get_user_data(event);
    const companion_u5_lvgl_frame_t *frame;
    uint16_t percent = 0U;
    lv_coord_t fill_width;
    if (ctx == NULL || view == NULL)
        return;
    frame = &view->last_frame;
    lv_obj_get_coords(obj, &area);
    lv_draw_rect_dsc_init(&d);
    d.bg_opa = LV_OPA_TRANSP;
    d.border_color = col(COMPANION_U5_UI_COLOR_BORDER_MUTED);
    d.border_width = 1;
    d.radius = 3;
    lv_draw_rect(ctx, &d, &area);
    lv_area_t terminal = {area.x2 + 1, area.y1 + 5, area.x2 + 3, area.y1 + 9};
    d.bg_color = col(COMPANION_U5_UI_COLOR_BORDER_MUTED);
    d.bg_opa = LV_OPA_COVER;
    d.border_width = 0;
    d.radius = 1;
    lv_draw_rect(ctx, &d, &terminal);
    /* Keep the fill visibly inside the shell while leaving room for the
     * percentage glyph.  The old 22px fill made the battery look like a
     * detached bar on the 320px panel. */
    area.x1 += 2;
    area.y1 += 3;
    fill_width = frame->battery_valid ? (lv_coord_t)((32U * frame->battery_per_mille) / 1000U) : 0;
    if (frame->battery_valid && fill_width < 2)
        fill_width = 2;
    area.x2 = area.x1 + fill_width;
    area.y2 -= 3;
    d.bg_color = col(C_GREEN);
    d.bg_opa = LV_OPA_COVER;
    d.border_width = 0;
    d.radius = 1;
    if (fill_width > 0)
        lv_draw_rect(ctx, &d, &area);
    lv_draw_label_dsc_t label;
    lv_draw_label_dsc_init(&label);
    label.color = col(COMPANION_U5_UI_COLOR_INK);
    label.font = &lv_font_montserrat_8;
    /* The percentage belongs to the green fill, not the shell.  Explicitly
     * center it because lv_draw_label defaults to left alignment. */
    label.align = LV_TEXT_ALIGN_CENTER;
    if (!frame->battery_valid)
        return;
    percent = (uint16_t)((frame->battery_per_mille + 5U) / 10U);
    if (percent > 100U)
        percent = 100U;
    char value[5];
    (void)snprintf(value, sizeof(value), "%u%%", (unsigned)percent);
    lv_area_t text_area = {area.x1, area.y1, area.x1 + 32, area.y2};
    lv_draw_label(ctx, &label, &text_area, value, NULL);
}

static void face_panel_draw_cb(lv_event_t *event) {
    lv_obj_t *obj = lv_event_get_target(event);
    lv_draw_ctx_t *ctx = lv_event_get_draw_ctx(event);
    lv_area_t area;
    if (obj == NULL || ctx == NULL)
        return;
    lv_obj_get_coords(obj, &area);
    /* The immutable atmosphere is preblended against this exact opaque fill.
     * Retain the original renderer if another owner changes the surface. */
    if (lv_obj_get_style_bg_color_filtered(obj, LV_PART_MAIN).full ==
            col(COMPANION_U5_UI_COLOR_FACE).full &&
        lv_obj_get_style_bg_opa(obj, LV_PART_MAIN) == LV_OPA_COVER &&
        lv_obj_get_style_bg_grad_dir(obj, LV_PART_MAIN) == LV_GRAD_DIR_NONE &&
        lv_obj_get_style_bg_img_src(obj, LV_PART_MAIN) == NULL &&
        lv_obj_get_style_blend_mode(obj, LV_PART_MAIN) == LV_BLEND_MODE_NORMAL &&
        lv_obj_get_style_radius(obj, LV_PART_MAIN) == 45 &&
        lv_obj_get_style_border_width(obj, LV_PART_MAIN) == 1) {
        companion_u5_face_backdrop_draw(ctx, &area);
    } else {
        companion_u5_face_backdrop_reference(ctx, &area);
    }
}

static void page_background_draw_cb(lv_event_t *event) {
    lv_obj_t *obj = lv_event_get_target(event);
    lv_draw_ctx_t *ctx = lv_event_get_draw_ctx(event);
    const companion_u5_lvgl_target_view_t *view = lv_event_get_user_data(event);
    lv_area_t area;
    lv_draw_rect_dsc_t d;
    if (obj == NULL || ctx == NULL)
        return;
    lv_obj_get_coords(obj, &area);
    lv_draw_rect_dsc_init(&d);
    const bool menu_page =
        view != NULL && (view->background_page == COMPANION_U5_LVGL_PAGE_MENU ||
                         view->background_page == COMPANION_U5_LVGL_PAGE_GAME_MENU);
    d.bg_color = col(menu_page ? COMPANION_U5_UI_COLOR_PANEL_MENU
                               : COMPANION_U5_UI_COLOR_PANEL_MENU_SELECTED);
    d.bg_opa = menu_page ? LV_OPA_20 : LV_OPA_40;
    d.border_width = 0;
    d.radius = 110;
    lv_area_t glow = {area.x1 + 28, area.y1 + 24, area.x2 - 28, area.y2 - 24};
    lv_draw_rect(ctx, &d, &glow);
    d.bg_color = col(menu_page ? COMPANION_U5_UI_COLOR_PANEL_MENU_ALT
                               : COMPANION_U5_UI_COLOR_PANEL_MENU_SIDE);
    d.bg_opa = menu_page ? LV_OPA_10 : LV_OPA_20;
    d.radius = 88;
    glow.x1 += 26;
    glow.y1 += 18;
    glow.x2 -= 26;
    glow.y2 -= 18;
    lv_draw_rect(ctx, &d, &glow);
    if (!menu_page && view != NULL && view->background_page == COMPANION_U5_LVGL_PAGE_GAME) {
        d.bg_color = col(COMPANION_U5_UI_COLOR_SLATE);
        d.bg_opa = LV_OPA_10;
        d.radius = 45;
        glow.x1 += 30;
        glow.y1 += 24;
        glow.x2 -= 30;
        glow.y2 -= 24;
        lv_draw_rect(ctx, &d, &glow);
    }
}

static void status_rail_draw_cb(lv_event_t *event) {
    lv_obj_t *obj = lv_event_get_target(event);
    lv_draw_ctx_t *ctx = lv_event_get_draw_ctx(event);
    lv_area_t area;
    if (obj == NULL || ctx == NULL)
        return;
    lv_obj_get_coords(obj, &area);
    /* The approved contract is one compact status group. Drawing the chips as
     * independent LVGL labels made their glyph boxes and marker dots overlap
     * on the small target font.  Keep the group in one draw pass with fixed
     * relative slots, so rasterizer metrics cannot change the spacing. */
    static const uint32_t colors[] = {C_GREEN, C_BLUE, C_ORANGE};
    /* Keep a one-pixel clearance between adjacent chips.  The previous S3
     * slot ended underneath the temperature marker on the 8 px font. */
    static const lv_coord_t dot_x[] = {8, 45, 78};
    static const lv_coord_t text_x[] = {14, 51, 84};
    /* Montserrat 8 is the smallest checked-in proportional font.  Give the
     * SAFE token enough measured room and tighten only this compact rail so
     * the final E is not clipped into the following network marker. */
    static const lv_coord_t text_w[] = {29, 23, 25};
    for (unsigned i = 0U; i < 3U; i++) {
        draw_dot(ctx, col(colors[i]), area.x1 + dot_x[i], area.y1 + 10, 2);
        lv_draw_label_dsc_t label;
        lv_draw_label_dsc_init(&label);
        label.color = col(colors[i]);
        label.font = &lv_font_montserrat_8;
        /* Use the font's native advance. Fixed slots provide the separation;
         * negative tracking only hides clipping by making glyphs illegible. */
        label.letter_space = 0;
        const char *value = i == 0U   ? lv_label_get_text(lv_obj_get_child(obj, 0))
                            : i == 1U ? lv_label_get_text(lv_obj_get_child(obj, 1))
                                      : lv_label_get_text(lv_obj_get_child(obj, 2));
        lv_area_t text_area = {area.x1 + text_x[i], area.y1 + 5,
                               area.x1 + text_x[i] + text_w[i] - 1, area.y1 + 15};
        /* Render the temperature as one bounded token so the degree mark
         * cannot collide with the battery shell. */
        const char *display = value == NULL ? "" : value;
        lv_draw_label(ctx, &label, &text_area, display, NULL);
    }
}

static void event_cb(lv_event_t *event) {
    companion_u5_lvgl_target_view_t *view = lv_event_get_user_data(event);
    /* cppcheck-suppress constVariablePointer -- LVGL event target is mutable by contract. */
    lv_obj_t *target = lv_event_get_target(event);
    if (view == NULL || target == NULL)
        return;
    if (target == o(view->back_button)) {
        view->pending_event = COMPANION_U5_LVGL_TOUCH_BACK;
        return;
    }
    for (unsigned i = 0U; i < 11U; i++)
        if (target == o(view->pin_keys[i])) {
            view->pending_event =
                i == 10U ? COMPANION_U5_LVGL_TOUCH_PIN_BACKSPACE
                : i == 9U
                    ? COMPANION_U5_LVGL_TOUCH_PIN_DIGIT_0
                    : (companion_u5_lvgl_touch_event_t)((unsigned)
                                                            COMPANION_U5_LVGL_TOUCH_PIN_DIGIT_1 +
                                                        i);
            return;
        }
    for (unsigned i = 0U; i < 4U; i++)
        if (target == o(view->control_buttons[i])) {
            static const companion_u5_lvgl_touch_event_t events[] = {
                COMPANION_U5_LVGL_TOUCH_REQUEST_CONFIGURATION,
                COMPANION_U5_LVGL_TOUCH_REQUEST_PROFILE_EDIT,
                COMPANION_U5_LVGL_TOUCH_REQUEST_RECOVERY,
                COMPANION_U5_LVGL_TOUCH_REQUEST_SETTINGS,
            };
            view->pending_event = events[i];
            return;
        }
    for (unsigned i = 0U; i < MENU_COUNT; i++) {
        lv_obj_t *card = o(view->menu_cards[i]);
        lv_obj_t *ancestor = target;
        while (ancestor != NULL && ancestor != card)
            ancestor = lv_obj_get_parent(ancestor);
        if (ancestor == card && !lv_obj_has_flag(card, LV_OBJ_FLAG_HIDDEN)) {
            view->pending_event =
                companion_u5_lvgl_menu_activation_event((companion_u5_lvgl_menu_item_t)i);
            return;
        }
    }
    for (unsigned i = 0U; i < GAME_COUNT; i++)
        if (target == o(view->game_cards[i])) {
            view->pending_event =
                (companion_u5_lvgl_touch_event_t)((unsigned)
                                                      COMPANION_U5_LVGL_TOUCH_GAME_SELECT_SNAKE +
                                                  i);
            return;
        }
    for (unsigned i = 0U; i < 5U; i++)
        if (target == o(view->game_control_buttons[i])) {
            view->pending_event = companion_u5_lvgl_game_control_event((uint8_t)i);
            return;
        }
}

static void language_cb(lv_event_t *event) {
    companion_u5_lvgl_target_view_t *view = lv_event_get_user_data(event);
    /* cppcheck-suppress constVariablePointer -- LVGL event target is mutable by contract. */
    lv_obj_t *target = lv_event_get_target(event);
    if (view == NULL)
        return;
    view->pending_event = target == o(view->language_chinese_button)
                              ? COMPANION_U5_LVGL_TOUCH_SET_LANGUAGE_CHINESE
                              : COMPANION_U5_LVGL_TOUCH_SET_LANGUAGE_ENGLISH;
}

static void hide_all(companion_u5_lvgl_target_view_t *v) {
    hide(o(v->page_background), true);
    hide(o(v->top_bar), true);
    hide(o(v->status_bar), true);
    hide(o(v->battery_fill), true);
    hide(o(v->battery_percent), true);
    hide(o(v->face_panel), true);
    hide(o(v->menu_label), true);
    hide(o(v->pin_title), true);
    hide(o(v->pin_hint), true);
    hide(o(v->detail_title), true);
    hide(o(v->detail_subtitle), true);
    hide(o(v->detail_body), true);
    hide(o(v->battery_fill), true);
    hide(o(v->battery_percent), true);
    hide(o(v->detail_heading), true);
    for (unsigned i = 0U; i < 4U; i++) {
        hide(o(v->detail_pill_labels[i]), true);
        hide(o(v->detail_pill_titles[i]), true);
    }
    hide(o(v->game_title), true);
    hide(o(v->game_body), true);
    for (unsigned i = 0U; i < 4U; i++) {
        hide(o(v->control_buttons[i]), true);
        hide(o(v->control_labels[i]), true);
    }
    hide(o(v->back_button), true);
    hide(o(v->language_english_button), true);
    hide(o(v->language_chinese_button), true);
    hide(o(v->battery_label), true);
    for (unsigned i = 0U; i < 4U; i++)
        hide(o(v->pin_dots[i]), true);
    for (unsigned i = 0U; i < 11U; i++)
        hide(o(v->pin_keys[i]), true);
    for (unsigned i = 0U; i < MENU_COUNT; i++) {
        hide(o(v->menu_cards[i]), true);
        hide(o(v->menu_card_icons[i]), true);
        hide(o(v->menu_card_kickers[i]), true);
        hide(o(v->menu_card_titles[i]), true);
        hide(o(v->menu_card_subtitles[i]), true);
    }
    for (unsigned i = 0U; i < GAME_COUNT; i++) {
        hide(o(v->game_cards[i]), true);
        hide(o(v->game_card_icons[i]), true);
        hide(o(v->game_card_labels[i]), true);
    }
    hide(o(v->game_board), true);
    hide(o(v->game_subtitle), true);
    hide(o(v->game_board_heading), true);
    for (unsigned i = 0U; i < COMPANION_U5_UI_GAME_SNAPSHOT_CAPACITY; i++)
        hide(o(v->game_board_cells[i]), true);
    for (unsigned i = 0U; i < 5U; i++) {
        hide(o(v->game_control_buttons[i]), true);
        hide(o(v->game_control_labels[i]), true);
    }
    hide(o(v->left_eye), true);
    hide(o(v->right_eye), true);
    hide(o(v->mouth), true);
    hide(o(v->safety_label), true);
    hide(o(v->network_label), true);
    hide(o(v->privacy_label), true);
    hide(o(v->environment_label), true);
}

static void status_rail(companion_u5_lvgl_target_view_t *v, const companion_u5_lvgl_frame_t *f) {
    hide(o(v->status_bar), false);
    hide(o(v->safety_label), true);
    hide(o(v->network_label), true);
    hide(o(v->environment_label), true);
    hide(o(v->battery_label), false); /* status_rail_draw_cb owns the complete text group;
                                         battery_draw_cb owns the shell and percentage. */
    hide(o(v->battery_fill), true);
    hide(o(v->battery_percent), true);
    lv_label_set_text(o(v->safety_label),
                      f->safety_state == COMPANION_SAFETY_ACTIVE ? "SAFE" : "WARN");
    lv_label_set_text(o(v->network_label), f->s3_network_available ? "S3" : "OFF");
    if (f->environment_sample_valid) {
        lv_label_set_text_fmt(o(v->environment_label), "%dC", (int)(f->temperature_centi_c / 100));
    } else {
        lv_label_set_text(o(v->environment_label), "--");
    }
}

bool companion_u5_lvgl_target_view_init(companion_u5_lvgl_target_view_t *v) {
    lv_obj_t *screen = lv_scr_act();
    if (v == NULL || screen == NULL)
        return false;
    *v = (companion_u5_lvgl_target_view_t){0};
    companion_u5_lvgl_render_attribution_init(&v->render_attribution);
    v->screen = screen;
    /* The physical 320x240 panel is the canvas itself. A rounded LVGL root
     * clips its corner pixels to the backend clear colour (white in the PC
     * port); keep the root opaque and square so no uninitialised corners leak
     * into captures. */
    panel(screen, C_BG, 0, 0U, 0);
    lv_obj_add_event_cb(screen, screen_frame_draw_cb, LV_EVENT_DRAW_POST, NULL);
    v->page_background = lv_obj_create(screen);
    panel(o(v->page_background), C_BG, 0, 0U, 0);
    v->background_page = COMPANION_U5_LVGL_PAGE_FACE;
    lv_obj_add_event_cb(o(v->page_background), page_background_draw_cb, LV_EVENT_DRAW_MAIN, v);
    lv_obj_set_size(o(v->page_background), W, H);
    lv_obj_align(o(v->page_background), LV_ALIGN_CENTER, 0, 0);
    lv_obj_move_background(o(v->page_background));
    v->top_bar = lv_obj_create(screen);
    panel(o(v->top_bar), C_BG, 0, COMPANION_U5_UI_COLOR_BORDER, 0);
    lv_obj_set_size(o(v->top_bar), 296, 1);
    lv_obj_align(o(v->top_bar), LV_ALIGN_TOP_MID, 0, 30);
    v->page_badge = text(screen, "COMPANION", 120, col(C_TEXT));
    compact(o(v->page_badge));
    lv_obj_set_style_text_align(o(v->page_badge), LV_TEXT_ALIGN_LEFT, LV_PART_MAIN);
    lv_obj_align(o(v->page_badge), LV_ALIGN_TOP_LEFT, 16, 10);
    v->page_hint = text(screen, "LOCKED", 80, col(C_MUTED));
    compact(o(v->page_hint));
    lv_obj_set_style_text_align(o(v->page_hint), LV_TEXT_ALIGN_RIGHT, LV_PART_MAIN);
    lv_obj_align(o(v->page_hint), LV_ALIGN_TOP_RIGHT, -16, 10);
    v->status_bar = lv_obj_create(screen);
    panel(o(v->status_bar), COMPANION_U5_UI_COLOR_STATUS_BAR, 8,
          COMPANION_U5_UI_COLOR_STATUS_BORDER, 1);
    lv_obj_set_size(o(v->status_bar), 156, 20);
    lv_obj_align(o(v->status_bar), LV_ALIGN_TOP_RIGHT, -14, 8);
    lv_obj_add_event_cb(o(v->status_bar), status_rail_draw_cb, LV_EVENT_DRAW_POST, NULL);
    /* Keep each status chip in a non-overlapping slot.  The battery shell is
     * custom-drawn at the right edge, so the text slots must end before x=72
     * in the 113 px rail; otherwise the temperature glyphs can be painted
     * underneath the shell on small-font/rasterizer variants. */
    v->safety_label = text(o(v->status_bar), "SAFE", 29, col(C_GREEN));
    v->network_label = text(o(v->status_bar), "S3", 23, col(C_BLUE));
    v->environment_label = text(o(v->status_bar), "--", 25, col(C_ORANGE));
    v->battery_label = lv_obj_create(o(v->status_bar));
    panel(o(v->battery_label), C_BG, 0, C_BG, 0);
    lv_obj_set_size(o(v->battery_label), 48, 16);
    lv_obj_add_event_cb(o(v->battery_label), battery_draw_cb, LV_EVENT_DRAW_MAIN, v);
    v->battery_fill = lv_obj_create(o(v->battery_label));
    v->battery_percent = text(o(v->battery_label), "", 32, col(COMPANION_U5_UI_COLOR_INK));
    compact(o(v->battery_percent));
    lv_obj_set_style_text_color(o(v->battery_percent), col(COMPANION_U5_UI_COLOR_INK),
                                LV_PART_MAIN);
    lv_obj_set_style_text_align(o(v->battery_percent), LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_set_pos(o(v->battery_percent), 3, 3);
    compact(o(v->safety_label));
    compact(o(v->network_label));
    compact(o(v->environment_label));
    compact(o(v->battery_label));
    lv_obj_align(o(v->safety_label), LV_ALIGN_LEFT_MID, 14, 0);
    lv_obj_align(o(v->network_label), LV_ALIGN_LEFT_MID, 51, 0);
    lv_obj_align(o(v->environment_label), LV_ALIGN_LEFT_MID, 84, 0);
    lv_obj_align(o(v->battery_label), LV_ALIGN_RIGHT_MID, -3, 0);
    v->face_panel = lv_obj_create(screen);
    panel(o(v->face_panel), COMPANION_U5_UI_COLOR_FACE, 45, COMPANION_U5_UI_COLOR_FACE_BORDER, 1);
    lv_obj_add_flag(o(v->face_panel), LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    lv_obj_add_event_cb(o(v->face_panel), face_panel_draw_cb, LV_EVENT_DRAW_MAIN, NULL);
    /* Match the approved 320x240 face surface: left/right 66 px,
     * top 55 px, 188x128. Keeping these bounds explicit prevents a two-pixel
     * drift that is visible around the panel edge in the simulator and on the
     * physical LCD. */
    lv_obj_set_size(o(v->face_panel), 188, 128);
    lv_obj_align(o(v->face_panel), LV_ALIGN_CENTER, 0, -1);
    v->left_eye = lv_obj_create(o(v->face_panel));
    v->right_eye = lv_obj_create(o(v->face_panel));
    panel(o(v->left_eye), COMPANION_U5_UI_COLOR_EYE, 15, 0, 0);
    panel(o(v->right_eye), COMPANION_U5_UI_COLOR_EYE, 15, 0, 0);
    lv_obj_set_style_shadow_width(o(v->left_eye), 12, LV_PART_MAIN);
    lv_obj_set_style_shadow_opa(o(v->left_eye), LV_OPA_20, LV_PART_MAIN);
    lv_obj_set_style_shadow_color(o(v->left_eye), col(C_BLUE), LV_PART_MAIN);
    lv_obj_set_style_shadow_width(o(v->right_eye), 12, LV_PART_MAIN);
    lv_obj_set_style_shadow_opa(o(v->right_eye), LV_OPA_20, LV_PART_MAIN);
    lv_obj_set_style_shadow_color(o(v->right_eye), col(C_BLUE), LV_PART_MAIN);
    lv_obj_set_size(o(v->left_eye), 39, 47);
    lv_obj_set_size(o(v->right_eye), 39, 47);
    lv_obj_align(o(v->left_eye), LV_ALIGN_TOP_LEFT, 37, 19);
    lv_obj_align(o(v->right_eye), LV_ALIGN_TOP_RIGHT, -36, 19);
    v->mouth = lv_obj_create(o(v->face_panel));
    panel(o(v->mouth), C_BG, 0, C_BG, 0);
    lv_obj_set_size(o(v->mouth), 54, 26);
    lv_obj_set_style_bg_opa(o(v->mouth), LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_align(o(v->mouth), LV_ALIGN_BOTTOM_MID, 0, -17);
    lv_obj_add_event_cb(o(v->mouth), mouth_draw_cb, LV_EVENT_DRAW_MAIN, v);
    v->menu_label = text(screen, "CHOOSE A SPACE", 220, col(C_MUTED));
    compact(o(v->menu_label));
    lv_obj_align(o(v->menu_label), LV_ALIGN_TOP_LEFT, 20, 43);
    for (unsigned i = 0U; i < MENU_COUNT; i++) {
        v->menu_cards[i] = lv_btn_create(screen);
        lv_obj_set_style_pad_all(o(v->menu_cards[i]), 0, LV_PART_MAIN);
        v->menu_card_icons[i] = lv_obj_create(o(v->menu_cards[i]));
        panel(o(v->menu_card_icons[i]), COMPANION_U5_UI_COLOR_INK, 18,
              COMPANION_U5_UI_COLOR_STATUS_BORDER, 1);
        lv_obj_add_event_cb(o(v->menu_card_icons[i]), card_graphic_draw_cb, LV_EVENT_DRAW_MAIN,
                            (void *)(uintptr_t)(i + 1U));
        v->menu_card_kickers[i] = text(o(v->menu_cards[i]), "", 106, col(C_MUTED));
        compact(o(v->menu_card_kickers[i]));
        v->menu_card_titles[i] = text(o(v->menu_cards[i]), "", 106, col(C_TEXT));
        compact(o(v->menu_card_titles[i]));
        v->menu_card_subtitles[i] = text(o(v->menu_cards[i]), "", 106, col(C_MUTED));
        compact(o(v->menu_card_subtitles[i]));
        lv_obj_add_event_cb(o(v->menu_cards[i]), event_cb, LV_EVENT_CLICKED, v);
        lv_obj_add_event_cb(o(v->menu_card_icons[i]), event_cb, LV_EVENT_CLICKED, v);
        lv_obj_add_event_cb(o(v->menu_card_kickers[i]), event_cb, LV_EVENT_CLICKED, v);
        lv_obj_add_event_cb(o(v->menu_card_titles[i]), event_cb, LV_EVENT_CLICKED, v);
        lv_obj_add_event_cb(o(v->menu_card_subtitles[i]), event_cb, LV_EVENT_CLICKED, v);
    }
    v->pin_title = text(screen, "Enter passcode", 220, col(C_TEXT));
    heading(o(v->pin_title));
    v->pin_hint = text(screen, "", 280, col(C_MUTED));
    compact(o(v->pin_hint));
    lv_obj_align(o(v->pin_title), LV_ALIGN_TOP_MID, 0, 52);
    lv_obj_align(o(v->pin_hint), LV_ALIGN_BOTTOM_MID, 0, -10);
    for (unsigned i = 0U; i < 4U; i++) {
        v->pin_dots[i] = lv_obj_create(screen);
        panel(o(v->pin_dots[i]), C_BG, 6, COMPANION_U5_UI_COLOR_PIN_BORDER, 1);
        lv_obj_set_size(o(v->pin_dots[i]), 9, 9);
        lv_obj_set_pos(o(v->pin_dots[i]), 129 + (lv_coord_t)i * 18, 77);
    }
    static const char *const keys[11] = {"1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "⌫"};
    for (unsigned i = 0U; i < 11U; i++) {
        v->pin_keys[i] = lv_btn_create(screen);
        v->pin_key_labels[i] = lv_label_create(o(v->pin_keys[i]));
        compact(o(v->pin_key_labels[i]));
        lv_label_set_text(o(v->pin_key_labels[i]), keys[i]);
        lv_obj_center(o(v->pin_key_labels[i]));
        panel(o(v->pin_keys[i]), COMPANION_U5_UI_COLOR_PIN_KEY, 8,
              COMPANION_U5_UI_COLOR_PIN_KEY_BORDER, 1);
        lv_obj_set_size(o(v->pin_keys[i]), 51, 21);
        unsigned row = i / 3U, column = i % 3U;
        if (i == 9U) {
            row = 3U;
            column = 0U;
        }
        if (i == 10U) {
            row = 3U;
            column = 1U;
        }
        lv_obj_set_pos(o(v->pin_keys[i]), 78 + (lv_coord_t)column * 56, 98 + (lv_coord_t)row * 26);
        lv_obj_add_event_cb(o(v->pin_keys[i]), event_cb, LV_EVENT_CLICKED, v);
    }
    v->detail_title = text(screen, "DETAIL", 260, col(C_TEXT));
    heading(o(v->detail_title));
    lv_obj_align(o(v->detail_title), LV_ALIGN_TOP_LEFT, 20, 44);
    v->detail_subtitle = text(screen, "", 280, col(C_MUTED));
    compact(o(v->detail_subtitle));
    lv_obj_align(o(v->detail_subtitle), LV_ALIGN_TOP_LEFT, 20, 64);
    v->detail_body = lv_obj_create(screen);
    lv_obj_set_size(o(v->detail_body), 280, 92);
    lv_obj_align(o(v->detail_body), LV_ALIGN_TOP_LEFT, 20, 88);
    panel(o(v->detail_body), COMPANION_U5_UI_COLOR_DETAIL, 18, COMPANION_U5_UI_COLOR_DETAIL_BORDER,
          1);
    v->detail_heading = text(o(v->detail_body), "", 250, col(COMPANION_U5_UI_COLOR_DETAIL_TEXT));
    compact(o(v->detail_heading));
    lv_obj_set_style_text_align(o(v->detail_heading), LV_TEXT_ALIGN_LEFT, LV_PART_MAIN);
    lv_obj_align(o(v->detail_heading), LV_ALIGN_TOP_LEFT, 12, 9);
    for (unsigned i = 0U; i < 4U; i++) {
        v->detail_pill_labels[i] = text(o(v->detail_body), "", 116, col(C_MUTED));
        compact(o(v->detail_pill_labels[i]));
        lv_obj_set_style_text_align(o(v->detail_pill_labels[i]), LV_TEXT_ALIGN_LEFT, LV_PART_MAIN);
        lv_obj_set_style_bg_color(o(v->detail_pill_labels[i]), col(COMPANION_U5_UI_COLOR_TEXT),
                                  LV_PART_MAIN);
        lv_obj_set_style_bg_opa(o(v->detail_pill_labels[i]), LV_OPA_0, LV_PART_MAIN);
        lv_obj_set_style_border_color(o(v->detail_pill_labels[i]), col(COMPANION_U5_UI_COLOR_TEXT),
                                      LV_PART_MAIN);
        lv_obj_set_style_border_opa(o(v->detail_pill_labels[i]), LV_OPA_10, LV_PART_MAIN);
        lv_obj_set_style_border_width(o(v->detail_pill_labels[i]), 1, LV_PART_MAIN);
        lv_obj_set_style_radius(o(v->detail_pill_labels[i]), 8, LV_PART_MAIN);
        lv_obj_set_style_pad_all(o(v->detail_pill_labels[i]), 5, LV_PART_MAIN);
        lv_obj_set_style_pad_top(o(v->detail_pill_labels[i]), 14, LV_PART_MAIN);
        lv_obj_set_size(o(v->detail_pill_labels[i]), 123, 27);
        lv_obj_align(o(v->detail_pill_labels[i]), LV_ALIGN_TOP_LEFT,
                     12 + (lv_coord_t)(i % 2U) * 130, 28 + (lv_coord_t)(i / 2U) * 30);
        v->detail_pill_titles[i] = text(o(v->detail_body), "", 116, col(C_TEXT));
        compact(o(v->detail_pill_titles[i]));
        lv_obj_set_style_text_align(o(v->detail_pill_titles[i]), LV_TEXT_ALIGN_LEFT, LV_PART_MAIN);
        lv_obj_set_style_bg_opa(o(v->detail_pill_titles[i]), LV_OPA_0, LV_PART_MAIN);
        lv_obj_set_style_border_width(o(v->detail_pill_titles[i]), 0, LV_PART_MAIN);
        lv_obj_set_size(o(v->detail_pill_titles[i]), 110, 9);
        lv_obj_set_pos(o(v->detail_pill_titles[i]), 18 + (lv_coord_t)(i % 2U) * 130,
                       32 + (lv_coord_t)(i / 2U) * 30);
    }
    v->back_button = lv_btn_create(screen);
    panel(o(v->back_button), COMPANION_U5_UI_COLOR_BUTTON, 9, COMPANION_U5_UI_COLOR_BUTTON_BORDER,
          1);
    lv_obj_set_size(o(v->back_button), 42, 24);
    lv_obj_align(o(v->back_button), LV_ALIGN_TOP_RIGHT, -18, 42);
    {
        lv_obj_t *back_label = lv_label_create(o(v->back_button));
        lv_label_set_text(back_label, LV_SYMBOL_LEFT);
        compact(back_label);
        lv_obj_center(back_label);
    }
    lv_obj_add_event_cb(o(v->back_button), event_cb, LV_EVENT_CLICKED, v);
    static const char *const control_names[] = {"CONFIG", "PROFILE", "RECOVER", "SETTINGS"};
    for (unsigned i = 0U; i < 4U; i++) {
        v->control_buttons[i] = lv_btn_create(screen);
        v->control_labels[i] = lv_label_create(o(v->control_buttons[i]));
        compact(o(v->control_labels[i]));
        lv_label_set_text(o(v->control_labels[i]), control_names[i]);
        lv_obj_center(o(v->control_labels[i]));
        lv_obj_set_size(o(v->control_buttons[i]), 66, 22);
        panel(o(v->control_buttons[i]), COMPANION_U5_UI_COLOR_BUTTON, 7,
              COMPANION_U5_UI_COLOR_BUTTON_BORDER, 1);
        lv_obj_set_pos(o(v->control_buttons[i]), 18 + (lv_coord_t)i * 70, 184);
        lv_obj_add_event_cb(o(v->control_buttons[i]), event_cb, LV_EVENT_CLICKED, v);
    }
    v->game_title = text(screen, "GAMES", 150, col(C_PINK));
    lv_obj_align(o(v->game_title), LV_ALIGN_TOP_LEFT, 20, 39);
    v->game_body = text(screen, "", 118, col(C_TEXT));
    compact(o(v->game_body));
    lv_obj_align(o(v->game_body), LV_ALIGN_TOP_LEFT, 186, 46);
    v->game_board = lv_obj_create(screen);
    panel(o(v->game_board), COMPANION_U5_UI_COLOR_GAME_BOARD, 12, COMPANION_U5_UI_COLOR_GAME_BORDER,
          1);
    lv_obj_add_event_cb(o(v->game_board), snake_board_draw_cb, LV_EVENT_DRAW_MAIN, v);
    for (unsigned i = 0U; i < GAME_COUNT; i++) {
        v->game_cards[i] = lv_btn_create(screen);
        lv_obj_set_style_pad_all(o(v->game_cards[i]), 0, LV_PART_MAIN);
        v->game_card_icons[i] = lv_obj_create(o(v->game_cards[i]));
        panel(o(v->game_card_icons[i]), COMPANION_U5_UI_COLOR_GAME_CARD, 10, C_PINK, 1);
        lv_obj_add_event_cb(o(v->game_card_icons[i]), game_tile_draw_cb, LV_EVENT_DRAW_MAIN,
                            (void *)(uintptr_t)(10U + i));
        v->game_card_labels[i] = text(o(v->game_cards[i]), "SNAKE", 80, col(C_TEXT));
        compact(o(v->game_card_labels[i]));
        lv_obj_add_event_cb(o(v->game_cards[i]), event_cb, LV_EVENT_CLICKED, v);
    }
    for (unsigned i = 0U; i < 5U; i++) {
        v->game_control_buttons[i] = lv_btn_create(screen);
        v->game_control_labels[i] = lv_label_create(o(v->game_control_buttons[i]));
        compact(o(v->game_control_labels[i]));
        lv_label_set_text(o(v->game_control_labels[i]), i == 0U   ? LV_SYMBOL_UP
                                                        : i == 1U ? LV_SYMBOL_DOWN
                                                        : i == 2U ? LV_SYMBOL_LEFT
                                                        : i == 3U ? LV_SYMBOL_RIGHT
                                                                  : LV_SYMBOL_PAUSE);
        lv_obj_center(o(v->game_control_labels[i]));
        lv_obj_set_size(o(v->game_control_buttons[i]), 32, 26);
        panel(o(v->game_control_buttons[i]), COMPANION_U5_UI_COLOR_GAME_BUTTON, 8,
              COMPANION_U5_UI_COLOR_GAME_BUTTON_BORDER, 1);
        lv_obj_add_event_cb(o(v->game_control_buttons[i]), event_cb, LV_EVENT_CLICKED, v);
    }
    v->language_english_button = lv_btn_create(screen);
    v->language_chinese_button = lv_btn_create(screen);
    v->language_english_label = lv_label_create(o(v->language_english_button));
    v->language_chinese_label = lv_label_create(o(v->language_chinese_button));
    panel(o(v->language_english_button), COMPANION_U5_UI_COLOR_BUTTON, 8,
          COMPANION_U5_UI_COLOR_BUTTON_BORDER, 1);
    panel(o(v->language_chinese_button), COMPANION_U5_UI_COLOR_BUTTON, 8,
          COMPANION_U5_UI_COLOR_BUTTON_BORDER, 1);
    lv_label_set_text(o(v->language_english_label), "English");
    lv_label_set_text(o(v->language_chinese_label), "中文");
    compact(o(v->language_english_label));
    lv_obj_set_style_text_color(o(v->language_english_label), col(C_TEXT), LV_PART_MAIN);
    lv_obj_set_style_text_font(o(v->language_chinese_label), &lv_font_simsun_16_cjk, LV_PART_MAIN);
    lv_obj_set_style_text_color(o(v->language_chinese_label), col(C_TEXT), LV_PART_MAIN);
    lv_obj_set_style_pad_all(o(v->language_english_button), 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(o(v->language_chinese_button), 0, LV_PART_MAIN);
    lv_obj_center(o(v->language_english_label));
    lv_obj_center(o(v->language_chinese_label));
    lv_obj_set_size(o(v->language_english_button), 112, 34);
    lv_obj_set_size(o(v->language_chinese_button), 112, 34);
    lv_obj_align(o(v->language_english_button), LV_ALIGN_CENTER, -60, 54);
    lv_obj_align(o(v->language_chinese_button), LV_ALIGN_CENTER, 60, 54);
    lv_obj_add_event_cb(o(v->language_english_button), language_cb, LV_EVENT_CLICKED, v);
    lv_obj_add_event_cb(o(v->language_chinese_button), language_cb, LV_EVENT_CLICKED, v);
    lv_obj_set_style_text_align(o(v->detail_title), LV_TEXT_ALIGN_LEFT, LV_PART_MAIN);
    lv_obj_set_style_text_align(o(v->detail_subtitle), LV_TEXT_ALIGN_LEFT, LV_PART_MAIN);
    lv_obj_set_style_text_align(o(v->game_title), LV_TEXT_ALIGN_LEFT, LV_PART_MAIN);
    lv_obj_set_style_text_align(o(v->game_body), LV_TEXT_ALIGN_LEFT, LV_PART_MAIN);
    v->game_subtitle = text(screen, "", 276, col(C_MUTED));
    compact(o(v->game_subtitle));
    lv_obj_set_style_text_align(o(v->game_subtitle), LV_TEXT_ALIGN_LEFT, LV_PART_MAIN);
    v->game_board_heading =
        text(o(v->game_board), "DEMO BOARD", 120, col(COMPANION_U5_UI_COLOR_DETAIL_TEXT));
    compact(o(v->game_board_heading));
    lv_obj_set_style_text_align(o(v->game_board_heading), LV_TEXT_ALIGN_LEFT, LV_PART_MAIN);
    lv_obj_set_pos(o(v->game_board_heading), 12, 9);
    /* The detail panel's measured straight-edge bounds require a
     * slightly larger outer radius than the default card radius. */
    lv_obj_set_style_radius(o(v->detail_body), 20, LV_PART_MAIN);
    /* Detail titles use the same 16 px hierarchy as the approved contract. */
    lv_obj_set_style_text_font(o(v->detail_title), &lv_font_montserrat_16, LV_PART_MAIN);
    lv_obj_set_x(o(v->detail_title), 22);
    /* Match the reference eye bloom with LVGL's native shadow; keep it soft and
     * bounded so it cannot create a hard circular halo or extra allocation. */
    lv_obj_set_style_shadow_width(o(v->left_eye), 20, LV_PART_MAIN);
    lv_obj_set_style_shadow_width(o(v->right_eye), 20, LV_PART_MAIN);
    lv_obj_set_style_shadow_opa(o(v->left_eye), LV_OPA_40, LV_PART_MAIN);
    lv_obj_set_style_shadow_opa(o(v->right_eye), LV_OPA_40, LV_PART_MAIN);
    hide_all(v);
    v->initialized = true;
    return true;
}

static void menu_render(companion_u5_lvgl_target_view_t *v, const companion_u5_lvgl_frame_t *f,
                        bool rebuild_window) {
    static const char *const names[] = {"Status",  "Device", "Network", "Privacy",
                                        "Control", "Games",  "Settings"};
    static const char *const kickers[] = {"STATUS",  "DEVICE", "NETWORK", "PRIVACY",
                                          "CONTROL", "GAMES",  "SETTINGS"};
    static const uint32_t surfaces[] = {
        COMPANION_U5_UI_COLOR_MENU_GREEN,  COMPANION_U5_UI_COLOR_MENU_CYAN,
        COMPANION_U5_UI_COLOR_MENU_BLUE,   COMPANION_U5_UI_COLOR_MENU_VIOLET,
        COMPANION_U5_UI_COLOR_MENU_ORANGE, COMPANION_U5_UI_COLOR_MENU_PINK,
        COMPANION_U5_UI_COLOR_MENU_VIOLET};
    static const uint32_t selected_bottoms[] = {
        COMPANION_U5_UI_COLOR_MENU_GREEN_DARK,  COMPANION_U5_UI_COLOR_MENU_CYAN_DARK,
        COMPANION_U5_UI_COLOR_MENU_BLUE_DARK,   COMPANION_U5_UI_COLOR_MENU_VIOLET_DARK,
        COMPANION_U5_UI_COLOR_MENU_ORANGE_DARK, COMPANION_U5_UI_COLOR_MENU_PINK_DARK,
        COMPANION_U5_UI_COLOR_MENU_VIOLET_DARK};
    static const uint32_t side_surfaces[] = {
        COMPANION_U5_UI_COLOR_MENU_SIDE_GREEN,  COMPANION_U5_UI_COLOR_MENU_SIDE_CYAN,
        COMPANION_U5_UI_COLOR_MENU_SIDE_BLUE,   COMPANION_U5_UI_COLOR_MENU_SIDE_VIOLET,
        COMPANION_U5_UI_COLOR_MENU_SIDE_ORANGE, COMPANION_U5_UI_COLOR_MENU_SIDE_PINK,
        COMPANION_U5_UI_COLOR_MENU_SIDE_VIOLET};
    const char *meta[MENU_COUNT];
    meta[COMPANION_U5_LVGL_MENU_STATUS] = f->environment_sample_valid ? "LIVE" : "WAIT";
    meta[COMPANION_U5_LVGL_MENU_DEVICE] =
        f->device_status == COMPANION_U5_DEVICE_STATUS_NOMINAL ? "READY" : "ATTENTION";
    meta[COMPANION_U5_LVGL_MENU_NETWORK] =
        f->s3_network_available ? "S3 ONLINE"
                                : (f->esp12f_network_available ? "ESP12F" : "OFFLINE");
    meta[COMPANION_U5_LVGL_MENU_PRIVACY] = f->privacy_attention_required ? "CHECK" : "READY";
    meta[COMPANION_U5_LVGL_MENU_CONTROL] = f->console_authorized ? "LOCAL ACCESS" : "READ ONLY";
    meta[COMPANION_U5_LVGL_MENU_GAMES] = "SNAKE";
    meta[COMPANION_U5_LVGL_MENU_SETTINGS] =
        f->language == COMPANION_U5_LVGL_LANGUAGE_CHINESE ? "中文" : "ENGLISH";
    companion_u5_lvgl_menu_item_t visible[3];
    if (!companion_u5_lvgl_menu_window(f->menu_item, &visible[0], &visible[1], &visible[2]))
        return;
    /* Keep the seven object handles for compatibility with the simulator and
     * event tree, but only configure the three cards that belong to the
     * current circular window. Hidden cards retain no stale visible surface. */
    if (rebuild_window) {
        for (unsigned i = 0U; i < MENU_COUNT; i++) {
            hide(o(v->menu_cards[i]), true);
            hide(o(v->menu_card_icons[i]), true);
            hide(o(v->menu_card_kickers[i]), true);
            hide(o(v->menu_card_titles[i]), true);
            hide(o(v->menu_card_subtitles[i]), true);
        }
    }
    for (unsigned slot = 0U; slot < 3U; slot++) {
        const companion_u5_lvgl_menu_item_t item = visible[slot];
        const int d = (int)slot - 1;
        const bool selected = slot == 1U;
        /* The approved visual contract renders the 118x122 card at 1.05 scale;
         * materialize that transformed surface explicitly for LVGL. */
        const lv_coord_t cw = selected ? 124 : 87;
        const lv_coord_t ch = selected ? 128 : 90;
        /* Selected cards use left/right 13 px insets: 124 - 26 = 98 px.
         * Keep the preview surface narrower, but do not shrink the selected
         * graphic container below the frozen contract width. */
        const lv_coord_t graphic_w = selected ? 98 : 62;
        const lv_coord_t graphic_h = selected ? 64 : 42;
        hide(o(v->menu_cards[item]), false);
        hide(o(v->menu_card_icons[item]), false);
        hide(o(v->menu_card_kickers[item]), false);
        hide(o(v->menu_card_titles[item]), false);
        hide(o(v->menu_card_subtitles[item]), false);
        lv_obj_set_size(o(v->menu_cards[item]), cw, ch);
        /* The carousel is anchored at y=58. Use explicit screen-space
         * coordinates so LVGL theme metrics cannot move the card baseline. */
        const lv_coord_t card_x = selected ? 98 : (d < 0 ? 4 : 229);
        const lv_coord_t card_y = selected ? 57 : 68;
        lv_obj_set_pos(o(v->menu_cards[item]), card_x, card_y);
        /* The approved contract uses one blue selection affordance regardless of
         * the card's semantic accent. The accent belongs to the graphic. */
        const uint32_t surface = surfaces[item];
        const uint32_t card_surface = selected ? surface : side_surfaces[item];
        panel(o(v->menu_cards[item]), card_surface, selected ? 26 : 24,
              selected ? C_BLUE : COMPANION_U5_UI_COLOR_MENU_BORDER, 1);
        gradient_surface(o(v->menu_cards[item]), card_surface,
                         selected ? selected_bottoms[item] : COMPANION_U5_UI_COLOR_MENU_UNSELECTED,
                         selected ? 26 : 24);
        const lv_coord_t actual_graphic_w = graphic_w;
        lv_obj_set_size(o(v->menu_card_icons[item]), actual_graphic_w, graphic_h);
        lv_obj_set_pos(o(v->menu_card_icons[item]), (cw - actual_graphic_w) / 2,
                       selected ? 14 : 10);
        static const uint32_t graphic_surfaces[] = {
            COMPANION_U5_UI_COLOR_GAME_ICON_TEAL,   COMPANION_U5_UI_COLOR_GAME_ICON_CYAN,
            COMPANION_U5_UI_COLOR_GAME_ICON_BLUE,   COMPANION_U5_UI_COLOR_GAME_ICON_VIOLET,
            COMPANION_U5_UI_COLOR_GAME_ICON_ORANGE, COMPANION_U5_UI_COLOR_GAME_ICON_PINK,
            COMPANION_U5_UI_COLOR_GAME_ICON_VIOLET};
        panel(o(v->menu_card_icons[item]), graphic_surfaces[item], 18,
              COMPANION_U5_UI_COLOR_STATUS_BORDER, 1);
        gradient_surface(o(v->menu_card_icons[item]), graphic_surfaces[item],
                         COMPANION_U5_UI_COLOR_GAME_GRADIENT_TOP, 18);
        lv_obj_set_style_border_color(o(v->menu_card_icons[item]),
                                      col(COMPANION_U5_UI_COLOR_STATUS_BORDER), LV_PART_MAIN);
        lv_label_set_text(o(v->menu_card_kickers[item]), kickers[item]);
        lv_label_set_text(o(v->menu_card_titles[item]), names[item]);
        lv_label_set_text(o(v->menu_card_subtitles[item]), meta[item]);
        lv_obj_set_style_text_align(o(v->menu_card_kickers[item]), LV_TEXT_ALIGN_LEFT,
                                    LV_PART_MAIN);
        lv_obj_set_style_text_align(o(v->menu_card_titles[item]), LV_TEXT_ALIGN_LEFT, LV_PART_MAIN);
        /* Card metadata is anchored to the lower-right edge of every card;
         * keeping the full card width and right-aligning here preserves that
         * anchor for both selected and preview cards. */
        lv_obj_set_style_text_align(o(v->menu_card_subtitles[item]), LV_TEXT_ALIGN_RIGHT,
                                    LV_PART_MAIN);
        lv_obj_set_width(o(v->menu_card_kickers[item]), cw - 26);
        lv_obj_set_width(o(v->menu_card_titles[item]), cw - 26);
        lv_obj_set_width(o(v->menu_card_subtitles[item]), cw - 26);
        lv_obj_set_height(o(v->menu_card_kickers[item]), 9);
        lv_obj_set_height(o(v->menu_card_titles[item]), selected ? 16 : 10);
        lv_obj_set_height(o(v->menu_card_subtitles[item]), 9);
        lv_obj_set_pos(o(v->menu_card_kickers[item]), 13, selected ? 77 : 55);
        lv_obj_set_pos(o(v->menu_card_titles[item]), 13, selected ? 89 : 66);
        lv_obj_set_pos(o(v->menu_card_subtitles[item]), 13, selected ? 106 : 78);
        if (selected) {
            regular(o(v->menu_card_titles[item]));
        } else {
            compact(o(v->menu_card_titles[item]));
        }
    }
}

static void invalidate_menu_window(companion_u5_lvgl_target_view_t *v,
                                   companion_u5_lvgl_menu_item_t selected) {
    companion_u5_lvgl_menu_item_t previous;
    companion_u5_lvgl_menu_item_t current;
    companion_u5_lvgl_menu_item_t next;
    const companion_u5_lvgl_menu_item_t *items[] = {&previous, &current, &next};

    if (v == NULL || !companion_u5_lvgl_menu_window(selected, &previous, &current, &next))
        return;
    for (unsigned slot = 0U; slot < 3U; slot++)
        lv_obj_invalidate(o(v->menu_cards[*items[slot]]));
}

static const char *game_state_text(companion_u5_fixed_game_state_t state) {
    switch (state) {
    case COMPANION_U5_FIXED_GAME_READY:
        return "READY";
    case COMPANION_U5_FIXED_GAME_RUNNING:
        return "RUNNING";
    case COMPANION_U5_FIXED_GAME_OVER:
        return "GAME OVER";
    case COMPANION_U5_FIXED_GAME_PAUSED:
        return "PAUSED";
    case COMPANION_U5_FIXED_GAME_FAULT:
        return "UNAVAILABLE";
    default:
        return "UNKNOWN";
    }
}

static uint32_t game_cell_color(uint8_t value) {
    static const uint32_t colors[] = {
        COMPANION_U5_UI_COLOR_GAME_CELL, C_CYAN, C_PINK, C_ORANGE, C_VIOLET, C_GREEN};

    return colors[value % (sizeof(colors) / sizeof(colors[0]))];
}

static void snake_board_draw_cb(lv_event_t *event) {
    lv_obj_t *obj = lv_event_get_target(event);
    lv_draw_ctx_t *ctx = lv_event_get_draw_ctx(event);
    companion_u5_lvgl_target_view_t *view = lv_event_get_user_data(event);
    companion_u5_lvgl_game_view_model_t model;
    lv_area_t area;
    lv_coord_t cell_width;
    lv_coord_t cell_height;

    if (obj == NULL || ctx == NULL || view == NULL ||
        !companion_u5_lvgl_game_view_project(&view->game_snapshot, &model) || model.width == 0U ||
        model.height == 0U)
        return;

    lv_obj_get_coords(obj, &area);
    cell_width = (lv_coord_t)((area.x2 - area.x1 - 7) / model.width);
    cell_height = (lv_coord_t)((area.y2 - area.y1 - 7) / model.height);
    if (cell_width < 2 || cell_height < 2)
        return;

    for (uint16_t index = 0U; index < model.cell_count; ++index) {
        lv_draw_rect_dsc_t cell;
        lv_area_t cell_area;
        lv_coord_t x = area.x1 + 4 + (lv_coord_t)(index % model.width) * cell_width;
        lv_coord_t y = area.y1 + 4 + (lv_coord_t)(index / model.width) * cell_height;

        lv_draw_rect_dsc_init(&cell);
        cell.bg_color = col(game_cell_color(model.cells[index]));
        cell.bg_opa = LV_OPA_COVER;
        cell.border_width = 0;
        cell.radius = model.cells[index] == 1U ? 3 : 1;
        cell_area.x1 = x;
        cell_area.y1 = y;
        cell_area.x2 = x + cell_width - 2;
        cell_area.y2 = y + cell_height - 2;
        lv_draw_rect(ctx, &cell, &cell_area);
    }
}

static void render_game(companion_u5_lvgl_target_view_t *view,
                        const companion_u5_lvgl_frame_t *frame) {
    companion_u5_lvgl_game_view_model_t model;
    const char *game_name;
    char status[40];
    uint16_t index;

    game_name = "Snake";
    lv_label_set_text(o(view->page_badge), game_name);
    lv_obj_set_style_text_color(o(view->page_badge), col(C_BLUE), LV_PART_MAIN);
    hide(o(view->game_title), false);
    hide(o(view->game_body), false);
    hide(o(view->game_board), false);
    lv_label_set_text(o(view->game_title), game_name);
    lv_obj_set_style_text_color(o(view->game_title), col(C_TEXT), LV_PART_MAIN);
    lv_obj_set_style_text_font(o(view->game_title), &lv_font_montserrat_16, LV_PART_MAIN);
    lv_obj_set_pos(o(view->game_title), 22, 44);
    lv_obj_set_pos(o(view->game_body), 220, 48);
    lv_obj_set_size(o(view->game_board), 184, 92);
    lv_obj_set_pos(o(view->game_board), 22, 88);
    panel(o(view->game_board), COMPANION_U5_UI_COLOR_DETAIL, 18,
          COMPANION_U5_UI_COLOR_DETAIL_BORDER, 1);

    if (!companion_u5_lvgl_game_view_project(&view->game_snapshot, &model) ||
        model.game != frame->game) {
        lv_label_set_text(o(view->game_body), "LOADING\nGAME DATA");
        for (index = 0U; index < COMPANION_U5_UI_GAME_SNAPSHOT_CAPACITY; index++) {
            hide(o(view->game_board_cells[index]), true);
        }
        for (index = 0U; index < 5U; index++) {
            hide(o(view->game_control_buttons[index]), true);
            hide(o(view->game_control_labels[index]), true);
        }
        return;
    }

    (void)snprintf(status, sizeof(status), "%lu\n%s", (unsigned long)model.score,
                   game_state_text(model.state));
    lv_label_set_text(o(view->game_body), status);
    for (index = 0U; index < 5U; index++) {
        static const char *const labels[] = {LV_SYMBOL_UP, LV_SYMBOL_DOWN, LV_SYMBOL_LEFT,
                                             LV_SYMBOL_RIGHT, LV_SYMBOL_PAUSE};
        const char *control_label = labels[index];
        if (index == 4U && model.state == COMPANION_U5_FIXED_GAME_PAUSED) {
            control_label = LV_SYMBOL_PLAY;
        } else if (index == 4U && model.state == COMPANION_U5_FIXED_GAME_OVER) {
            control_label = LV_SYMBOL_REFRESH;
        }
        hide(o(view->game_control_buttons[index]), false);
        hide(o(view->game_control_labels[index]), false);
        lv_label_set_text(o(view->game_control_labels[index]), control_label);
        lv_obj_set_size(o(view->game_control_buttons[index]), 32, 24);
        panel(o(view->game_control_buttons[index]), COMPANION_U5_UI_COLOR_GAME_BUTTON, 8,
              COMPANION_U5_UI_COLOR_GAME_BUTTON_BORDER, 1);
        static const lv_coord_t positions[5][2] = {
            {238, 101}, {238, 159}, {220, 130}, {256, 130}, {238, 130}};
        lv_obj_set_pos(o(view->game_control_buttons[index]), positions[index][0],
                       positions[index][1]);
        lv_obj_center(o(view->game_control_labels[index]));
    }
}

static const char *uart_state_text(companion_u5_s3_link_state_t state) {
    switch (state) {
    case COMPANION_U5_S3_LINK_HEALTHY:
        return "ONLINE";
    case COMPANION_U5_S3_LINK_UNAVAILABLE:
        return "OFFLINE";
    default:
        return "UNKNOWN";
    }
}

static void update_detail_content(companion_u5_lvgl_target_view_t *view,
                                  const companion_u5_lvgl_frame_t *frame) {
    const char *pill_titles[4] = {"", "", "", ""};
    const char *pill_bodies[4] = {"", "", "", ""};
    char values[4][20] = {{0}};

    if (view == NULL || frame == NULL)
        return;
    if (frame->menu_item == COMPANION_U5_LVGL_MENU_STATUS) {
        if (frame->environment_sample_valid) {
            const int32_t temperature = frame->temperature_centi_c;
            const uint32_t magnitude = (uint32_t)(temperature < 0 ? -temperature : temperature);
            (void)snprintf(values[0], sizeof(values[0]), "%s%lu.%02lu C",
                           temperature < 0 ? "-" : "", (unsigned long)(magnitude / 100U),
                           (unsigned long)(magnitude % 100U));
            (void)snprintf(values[1], sizeof(values[1]), "%u%%",
                           (unsigned)(frame->humidity_centipercent / 100U));
        } else {
            const char *state =
                frame->environment_freshness == COMPANION_U5_LVGL_FACT_STALE ? "STALE" : "UNKNOWN";
            (void)snprintf(values[0], sizeof(values[0]), "%s", state);
            (void)snprintf(values[1], sizeof(values[1]), "%s", state);
        }
        if (frame->tof_valid)
            (void)snprintf(values[2], sizeof(values[2]), "%u mm", (unsigned)frame->tof_distance_mm);
        else
            (void)snprintf(values[2], sizeof(values[2]), "%s",
                           frame->tof_freshness == COMPANION_U5_LVGL_FACT_STALE ? "STALE"
                                                                                : "UNKNOWN");
        (void)snprintf(values[3], sizeof(values[3]), "%s",
                       frame->imu_valid ? (frame->imu_stable ? "STABLE" : "MOVING")
                       : frame->imu_freshness == COMPANION_U5_LVGL_FACT_STALE ? "STALE"
                                                                              : "UNKNOWN");
        for (unsigned i = 0U; i < 4U; i++)
            pill_titles[i] = values[i];
    } else if (frame->menu_item == COMPANION_U5_LVGL_MENU_NETWORK) {
        pill_titles[0] = "S3 LINK";
        pill_titles[1] = "ESP-12F";
        pill_titles[2] = "BLE";
        pill_titles[3] = "UART";
        pill_bodies[0] = frame->s3_network_available ? "ONLINE" : "OFFLINE";
        pill_bodies[1] = frame->esp12f_network_available ? "ONLINE" : "OFFLINE";
        pill_bodies[2] = "UNAVAILABLE";
        pill_bodies[3] = uart_state_text(frame->s3_uart_state);
    } else if (frame->menu_item == COMPANION_U5_LVGL_MENU_DEVICE) {
        pill_titles[0] = "U5 STATUS";
        pill_titles[1] = "SENSORS";
        pill_titles[2] = "IMU";
        pill_titles[3] = "TOF";
        pill_bodies[0] = frame->device_text;
        pill_bodies[1] =
            frame->device_status == COMPANION_U5_DEVICE_STATUS_NOMINAL ? "AVAILABLE" : "CHECK";
        pill_bodies[2] = frame->imu_valid ? (frame->imu_stable ? "STABLE" : "MOVING")
                         : frame->imu_freshness == COMPANION_U5_LVGL_FACT_STALE ? "STALE"
                                                                                : "UNKNOWN";
        pill_bodies[3] = frame->tof_valid                                       ? "AVAILABLE"
                         : frame->tof_freshness == COMPANION_U5_LVGL_FACT_STALE ? "STALE"
                                                                                : "UNKNOWN";
    } else if (frame->menu_item == COMPANION_U5_LVGL_MENU_PRIVACY) {
        pill_titles[0] = "CAMERA";
        pill_titles[1] = "MICROPHONE";
        pill_titles[2] = "ACCESS";
        pill_titles[3] = "AUTHORITY";
        pill_bodies[0] = frame->camera_privacy_text;
        pill_bodies[1] = frame->microphone_privacy_text;
        pill_bodies[2] = frame->privacy_attention_required ? "ATTENTION" : "READY";
        pill_bodies[3] = frame->console_authorized ? "LOCAL ACCESS" : "READ ONLY";
    } else if (frame->menu_item == COMPANION_U5_LVGL_MENU_CONTROL) {
        pill_titles[0] = "AUTHORITY";
        pill_titles[1] = "ACTION";
        pill_titles[2] = "SAFETY";
        pill_titles[3] = "REQUEST";
        pill_bodies[0] = frame->console_authorized ? "LOCAL ACCESS" : "READ ONLY";
        pill_bodies[1] = frame->action_text;
        pill_bodies[2] = frame->safety_text;
        pill_bodies[3] =
            frame->pending_request != COMPANION_U5_LVGL_REQUEST_NONE ? "PENDING" : "IDLE";
    } else if (frame->menu_item == COMPANION_U5_LVGL_MENU_SETTINGS) {
        pill_titles[0] = "LANGUAGE";
        pill_titles[1] = "ENGLISH";
        pill_titles[2] = "中文";
        pill_titles[3] = "PERSISTENCE";
        pill_bodies[0] = frame->language == COMPANION_U5_LVGL_LANGUAGE_CHINESE ? "中文" : "ENGLISH";
        pill_bodies[1] =
            frame->language == COMPANION_U5_LVGL_LANGUAGE_ENGLISH ? "SELECTED" : "AVAILABLE";
        pill_bodies[2] = frame->language == COMPANION_U5_LVGL_LANGUAGE_CHINESE ? "已选择" : "可用";
        pill_bodies[3] = "NOT CONFIGURED";
    } else if (frame->menu_item == COMPANION_U5_LVGL_MENU_GAMES) {
        pill_titles[0] = "GAMES";
        pill_titles[1] = "SNAKE";
        pill_titles[2] = "MODE";
        pill_titles[3] = "INPUT";
        pill_bodies[0] = "AVAILABLE";
        pill_bodies[1] = "PLAYABLE";
        pill_bodies[2] = "CLASSIC";
        pill_bodies[3] = "TOUCH";
    }
    for (unsigned i = 0U; i < 4U; i++) {
        label_set_text_if_changed(o(view->detail_pill_titles[i]), pill_titles[i]);
        label_set_text_if_changed(o(view->detail_pill_labels[i]), pill_bodies[i]);
    }
    if (frame->menu_item == COMPANION_U5_LVGL_MENU_SETTINGS) {
        static const char *const english_titles[] = {"LANGUAGE", "ENGLISH", "CHINESE",
                                                     "PERSISTENCE"};
        static const char *const english_bodies[] = {"ENGLISH", "SELECTED", "AVAILABLE",
                                                     "NOT CONFIGURED"};
        static const char *const chinese_bodies[] = {"语言: 中文", "英语: 可选", "中文: 已选",
                                                     "保存: 未配置"};
        const bool chinese = frame->language == COMPANION_U5_LVGL_LANGUAGE_CHINESE;

        label_set_text_if_changed(o(view->detail_title), chinese ? "设置" : "Settings");
        label_set_text_if_changed(o(view->detail_subtitle),
                                  chinese ? "选择界面语言"
                                          : "EN / ZH\nLive view for the selected capability.");
        label_set_text_if_changed(o(view->detail_heading), chinese ? "语言选项" : "LANGUAGE");
        lv_obj_set_style_text_font(o(view->detail_title),
                                   chinese ? &lv_font_simsun_settings_16 : &lv_font_montserrat_16,
                                   LV_PART_MAIN);
        lv_obj_set_style_text_font(o(view->detail_subtitle),
                                   chinese ? &lv_font_simsun_settings_16 : &lv_font_montserrat_8,
                                   LV_PART_MAIN);
        lv_obj_set_style_text_font(o(view->detail_heading),
                                   chinese ? &lv_font_simsun_settings_16 : &lv_font_montserrat_8,
                                   LV_PART_MAIN);
        lv_obj_set_size(o(view->detail_body), 280, chinese ? 100 : 92);
        for (unsigned iU = 0U; iU < 4U; iU++) {
            lv_obj_t *title = o(view->detail_pill_titles[iU]);
            lv_obj_t *body = o(view->detail_pill_labels[iU]);
            label_set_text_if_changed(title, chinese ? "" : english_titles[iU]);
            label_set_text_if_changed(body, chinese ? chinese_bodies[iU] : english_bodies[iU]);
            hide(title, chinese);
            lv_obj_set_style_text_font(
                body, chinese ? &lv_font_simsun_settings_16 : &lv_font_montserrat_8, LV_PART_MAIN);
            lv_obj_set_style_pad_all(body, chinese ? 0 : 5, LV_PART_MAIN);
            lv_obj_set_style_pad_top(body, chinese ? 7 : 14, LV_PART_MAIN);
            lv_obj_set_size(body, 123, chinese ? 34 : 27);
            lv_obj_set_pos(body, 12 + (lv_coord_t)(iU % 2U) * 130,
                           (chinese ? 24 : 28) + (lv_coord_t)(iU / 2U) * (chinese ? 36 : 30));
        }
        lv_obj_set_size(o(view->language_english_button), 112, 28);
        lv_obj_set_size(o(view->language_chinese_button), 112, 28);
        lv_obj_align(o(view->language_english_button), LV_ALIGN_TOP_LEFT, 34, 199);
        lv_obj_align(o(view->language_chinese_button), LV_ALIGN_TOP_LEFT, 174, 199);
        lv_obj_center(o(view->language_english_label));
        lv_obj_center(o(view->language_chinese_label));
        lv_obj_set_style_border_color(o(view->language_english_button),
                                      col(chinese ? COMPANION_U5_UI_COLOR_BUTTON_BORDER : C_BLUE),
                                      LV_PART_MAIN);
        lv_obj_set_style_border_color(o(view->language_chinese_button),
                                      col(chinese ? C_BLUE : COMPANION_U5_UI_COLOR_BUTTON_BORDER),
                                      LV_PART_MAIN);
        lv_obj_set_style_text_font(o(view->language_english_label), &lv_font_montserrat_12,
                                   LV_PART_MAIN);
        lv_obj_set_style_text_font(o(view->language_chinese_label), &lv_font_simsun_16_cjk,
                                   LV_PART_MAIN);
    }
    if (frame->menu_item == COMPANION_U5_LVGL_MENU_CONTROL) {
        for (unsigned i = 0U; i < 4U; i++) {
            hide(o(view->control_buttons[i]), !frame->console_authorized);
            hide(o(view->control_labels[i]), !frame->console_authorized);
        }
    }
}

bool companion_u5_lvgl_target_view_update(companion_u5_lvgl_target_view_t *v,
                                          const companion_u5_lvgl_frame_t *f) {
    uint8_t dirty;
    if (v == NULL || f == NULL || !v->initialized || !f->valid)
        return false;
    dirty = v->frame_cache_valid ? companion_u5_lvgl_frame_dirty(&v->last_frame, f)
                                 : COMPANION_U5_LVGL_DIRTY_FULL;
    companion_u5_lvgl_render_attribution_record_frame(&v->render_attribution, f->page, f->menu_item,
                                                      dirty);
    if (dirty == COMPANION_U5_LVGL_DIRTY_NONE) {
        memcpy(&v->last_frame, f, sizeof(*f));
        return true;
    }
    if (dirty == COMPANION_U5_LVGL_DIRTY_MENU && f->page == COMPANION_U5_LVGL_PAGE_MENU) {
        const companion_u5_lvgl_menu_item_t previous_item = v->last_frame.menu_item;
        const bool selection_changed = previous_item != f->menu_item;
        memcpy(&v->last_frame, f, sizeof(*f));
        /* Rebuild visibility when the selection moves so the former side
         * cards cannot remain materialized behind the new three-card window.
         * Metadata-only updates keep the existing object topology. */
        menu_render(v, f, selection_changed);
        if (selection_changed)
            invalidate_menu_window(v, previous_item);
        invalidate_menu_window(v, f->menu_item);
        return true;
    }
    if ((dirty & COMPANION_U5_LVGL_DIRTY_FULL) == 0U && f->page == COMPANION_U5_LVGL_PAGE_FACE) {
        v->face_pose =
            f->assistant_emotion_valid
                ? companion_u5_lvgl_assistant_face_pose_project(true, f->assistant_emotion)
                : companion_u5_lvgl_face_pose_project(f->emotion_valid, f->emotion_valence,
                                                      f->emotion_confidence);
        memcpy(&v->last_frame, f, sizeof(*f));
        if ((dirty & COMPANION_U5_LVGL_DIRTY_STATUS_RAIL) != 0U) {
            status_rail(v, f);
            lv_obj_invalidate(o(v->status_bar));
        }
        if ((dirty & COMPANION_U5_LVGL_DIRTY_FACE) != 0U)
            lv_obj_invalidate(o(v->face_panel));
        return true;
    }
    if ((dirty & COMPANION_U5_LVGL_DIRTY_FULL) == 0U && f->page == COMPANION_U5_LVGL_PAGE_DETAIL) {
        memcpy(&v->last_frame, f, sizeof(*f));
        update_detail_content(v, f);
        return true;
    }
    if (dirty == COMPANION_U5_LVGL_DIRTY_GAME && f->page == COMPANION_U5_LVGL_PAGE_GAME &&
        v->frame_cache_valid) {
        memcpy(&v->last_frame, f, sizeof(*f));
        render_game(v, f);
        lv_obj_invalidate(o(v->game_board));
        return true;
    }
    v->face_pose = f->assistant_emotion_valid
                       ? companion_u5_lvgl_assistant_face_pose_project(true, f->assistant_emotion)
                       : companion_u5_lvgl_face_pose_project(f->emotion_valid, f->emotion_valence,
                                                             f->emotion_confidence);
    hide_all(v);
    v->background_page = f->page;
    screen_background(o(v->screen), f->page);
    if (f->page == COMPANION_U5_LVGL_PAGE_MENU || f->page == COMPANION_U5_LVGL_PAGE_DETAIL ||
        f->page == COMPANION_U5_LVGL_PAGE_GAME_MENU || f->page == COMPANION_U5_LVGL_PAGE_GAME)
        hide(o(v->page_background), false);
    lv_label_set_text(o(v->page_badge), f->page == COMPANION_U5_LVGL_PAGE_MENU        ? "MENU"
                                        : f->page == COMPANION_U5_LVGL_PAGE_PIN       ? "UNLOCK"
                                        : f->page == COMPANION_U5_LVGL_PAGE_DETAIL    ? "DETAIL"
                                        : f->page == COMPANION_U5_LVGL_PAGE_GAME_MENU ? "GAMES"
                                        : f->page == COMPANION_U5_LVGL_PAGE_GAME ? "GAME"
                                                                                 : "COMPANION");
    lv_obj_set_style_text_color(
        o(v->page_badge),
        col(f->page == COMPANION_U5_LVGL_PAGE_GAME || f->page == COMPANION_U5_LVGL_PAGE_GAME_MENU
                ? C_PINK
            : f->page == COMPANION_U5_LVGL_PAGE_FACE ? C_TEXT
                                                     : C_BLUE),
        LV_PART_MAIN);
    if (f->page == COMPANION_U5_LVGL_PAGE_PIN) {
        static const char *const pin_hints[COMPANION_U5_LVGL_PIN_FEEDBACK_COUNT] = {
            "ENTER ACCOUNT PIN", "AUTH SERVICE UNAVAILABLE",     "CHECKING PIN...",
            "INCORRECT PIN",     "TOO MANY ATTEMPTS - WAIT 60S", "SET UP OWNER IN APP"};
        const bool error = f->pin_feedback != COMPANION_U5_LVGL_PIN_FEEDBACK_PROMPT &&
                           f->pin_feedback != COMPANION_U5_LVGL_PIN_FEEDBACK_CHECKING;
        const char *pin_hint = (unsigned)f->pin_feedback < COMPANION_U5_LVGL_PIN_FEEDBACK_COUNT
                                   ? pin_hints[f->pin_feedback]
                                   : "AUTH SERVICE UNAVAILABLE";
        heading(o(v->pin_title));
        hide(o(v->pin_title), false);
        hide(o(v->pin_hint), false);
        label_set_text_if_changed(o(v->pin_hint), pin_hint);
        lv_obj_set_style_text_color(o(v->pin_hint), col(error ? C_PINK : C_MUTED), LV_PART_MAIN);
        for (unsigned i = 0; i < 4; i++) {
            hide(o(v->pin_dots[i]), false);
            lv_obj_set_style_bg_color(o(v->pin_dots[i]),
                                      i < f->pin_length ? col(C_VIOLET) : col(C_BG), LV_PART_MAIN);
            lv_obj_set_style_bg_opa(o(v->pin_dots[i]), LV_OPA_COVER, LV_PART_MAIN);
            lv_obj_invalidate(o(v->pin_dots[i]));
        }
        for (unsigned i = 0; i < 11; i++) {
            hide(o(v->pin_keys[i]), false);
            hide(o(v->pin_key_labels[i]), false);
        }
        lv_label_set_text(o(v->page_hint), "PIN");
        lv_obj_align(o(v->page_hint), LV_ALIGN_TOP_RIGHT, -16, 10);
    } else if (f->page == COMPANION_U5_LVGL_PAGE_MENU) {
        menu_render(v, f, true);
        lv_label_set_text(o(v->page_hint), "");
        hide(o(v->menu_label), false);
    } else if (f->page == COMPANION_U5_LVGL_PAGE_DETAIL) {
        const char *title = f->menu_item == COMPANION_U5_LVGL_MENU_NETWORK   ? "Network"
                            : f->menu_item == COMPANION_U5_LVGL_MENU_PRIVACY ? "Privacy"
                            : f->menu_item == COMPANION_U5_LVGL_MENU_STATUS  ? "Status"
                            : f->menu_item == COMPANION_U5_LVGL_MENU_DEVICE  ? "Device"
                            : f->menu_item == COMPANION_U5_LVGL_MENU_CONTROL ? "Control"
                            : f->menu_item == COMPANION_U5_LVGL_MENU_GAMES   ? "Games"
                                                                             : "Settings";
        const char *badge = f->menu_item == COMPANION_U5_LVGL_MENU_NETWORK   ? "NETWORK"
                            : f->menu_item == COMPANION_U5_LVGL_MENU_PRIVACY ? "PRIVACY"
                            : f->menu_item == COMPANION_U5_LVGL_MENU_STATUS  ? "STATUS"
                            : f->menu_item == COMPANION_U5_LVGL_MENU_DEVICE  ? "DEVICE"
                            : f->menu_item == COMPANION_U5_LVGL_MENU_CONTROL ? "CONTROL"
                            : f->menu_item == COMPANION_U5_LVGL_MENU_GAMES   ? "GAMES"
                                                                             : "SETTINGS";
        lv_label_set_text(o(v->page_badge), badge);
        lv_label_set_text(o(v->page_hint), "DETAIL");
        lv_obj_align(o(v->page_hint), LV_ALIGN_TOP_RIGHT, -16, 10);
        hide(o(v->detail_title), false);
        hide(o(v->detail_subtitle), false);
        hide(o(v->detail_body), false);
        hide(o(v->detail_heading), false);
        for (unsigned i = 0U; i < 4U; i++) {
            hide(o(v->detail_pill_labels[i]), false);
            hide(o(v->detail_pill_titles[i]), false);
            lv_obj_set_style_text_font(o(v->detail_pill_labels[i]), &lv_font_montserrat_8,
                                       LV_PART_MAIN);
            lv_obj_set_style_pad_all(o(v->detail_pill_labels[i]), 5, LV_PART_MAIN);
            lv_obj_set_style_pad_top(o(v->detail_pill_labels[i]), 14, LV_PART_MAIN);
            lv_obj_set_size(o(v->detail_pill_labels[i]), 123, 27);
            lv_obj_set_pos(o(v->detail_pill_labels[i]), 12 + (lv_coord_t)(i % 2U) * 130,
                           28 + (lv_coord_t)(i / 2U) * 30);
            lv_obj_set_size(o(v->detail_pill_titles[i]), 110, 9);
            lv_obj_set_pos(o(v->detail_pill_titles[i]), 18 + (lv_coord_t)(i % 2U) * 130,
                           32 + (lv_coord_t)(i / 2U) * 30);
        }
        hide(o(v->back_button), false);
        heading(o(v->detail_title));
        lv_obj_set_style_text_font(o(v->detail_title), &lv_font_montserrat_16, LV_PART_MAIN);
        lv_obj_set_style_text_font(o(v->detail_subtitle), &lv_font_montserrat_8, LV_PART_MAIN);
        lv_obj_set_style_text_font(o(v->detail_heading), &lv_font_montserrat_8, LV_PART_MAIN);
        lv_obj_set_size(o(v->detail_body), 280, 92);
        lv_label_set_text(o(v->detail_title), title);
        lv_label_set_text(o(v->detail_subtitle),
                          f->menu_item == COMPANION_U5_LVGL_MENU_NETWORK
                              ? "Wi-Fi / ESP-12F\nLive view for the selected capability."
                          : f->menu_item == COMPANION_U5_LVGL_MENU_DEVICE
                              ? "U5 + sensors\nLive view for the selected capability."
                          : f->menu_item == COMPANION_U5_LVGL_MENU_PRIVACY
                              ? "Lock and access\nLive view for the selected capability."
                          : f->menu_item == COMPANION_U5_LVGL_MENU_STATUS
                              ? "System pulse\nLive view for the selected capability."
                          : f->menu_item == COMPANION_U5_LVGL_MENU_CONTROL
                              ? "Safe controls\nLive view for the selected capability."
                          : f->menu_item == COMPANION_U5_LVGL_MENU_GAMES
                              ? "Touch games\nLive view for the selected capability."
                              : "EN / ZH\nLive view for the selected capability.");
        lv_label_set_text(o(v->detail_heading),
                          f->menu_item == COMPANION_U5_LVGL_MENU_NETWORK   ? "LINKS"
                          : f->menu_item == COMPANION_U5_LVGL_MENU_PRIVACY ? "ACCESS POLICY"
                          : f->menu_item == COMPANION_U5_LVGL_MENU_STATUS  ? "LIVE ENVIRONMENT"
                          : f->menu_item == COMPANION_U5_LVGL_MENU_DEVICE  ? "BOARD HEALTH"
                          : f->menu_item == COMPANION_U5_LVGL_MENU_CONTROL ? "CONTROL GUARD"
                          : f->menu_item == COMPANION_U5_LVGL_MENU_GAMES   ? "SELECT A GAME"
                                                                           : "LANGUAGE");
        update_detail_content(v, f);
        if (f->menu_item == COMPANION_U5_LVGL_MENU_SETTINGS) {
            hide(o(v->language_english_button), false);
            hide(o(v->language_chinese_button), false);
        }
    } else if (f->page == COMPANION_U5_LVGL_PAGE_GAME_MENU) {
        lv_label_set_text(o(v->page_badge), "GAMES");
        lv_label_set_text(o(v->page_hint), "DETAIL");
        lv_obj_align(o(v->page_hint), LV_ALIGN_TOP_RIGHT, -16, 10);
        hide(o(v->game_title), false);
        hide(o(v->game_body), false);
        hide(o(v->back_button), false);
        lv_label_set_text(o(v->game_title), "Games");
        lv_label_set_text(o(v->game_body), "SNAKE READY");
        lv_obj_set_style_text_align(o(v->game_body), LV_TEXT_ALIGN_LEFT, LV_PART_MAIN);
        lv_obj_set_style_text_color(o(v->game_body), col(COMPANION_U5_UI_COLOR_DETAIL_TEXT),
                                    LV_PART_MAIN);
        lv_obj_set_style_bg_color(o(v->game_body), col(COMPANION_U5_UI_COLOR_DETAIL), LV_PART_MAIN);
        lv_obj_set_style_bg_opa(o(v->game_body), LV_OPA_COVER, LV_PART_MAIN);
        lv_obj_set_style_border_color(o(v->game_body), col(COMPANION_U5_UI_COLOR_DETAIL_BORDER),
                                      LV_PART_MAIN);
        lv_obj_set_style_border_width(o(v->game_body), 1, LV_PART_MAIN);
        lv_obj_set_style_radius(o(v->game_body), 18, LV_PART_MAIN);
        lv_obj_set_style_pad_all(o(v->game_body), 12, LV_PART_MAIN);
        lv_obj_set_size(o(v->game_body), 276, 92);
        lv_obj_align(o(v->game_body), LV_ALIGN_TOP_LEFT, 22, 88);
        heading(o(v->game_title));
        lv_obj_set_pos(o(v->game_title), 20, 39);
        for (unsigned i = 0; i < GAME_COUNT; i++) {
            hide(o(v->game_cards[i]), false);
            hide(o(v->game_card_icons[i]), false);
            hide(o(v->game_card_labels[i]), false);
            lv_obj_set_size(o(v->game_cards[i]), 78, 52);
            panel(o(v->game_cards[i]), COMPANION_U5_UI_COLOR_GAME_CARD, 10, C_PINK, 1);
            lv_obj_align(o(v->game_cards[i]), LV_ALIGN_TOP_LEFT, 36 + (lv_coord_t)i * 85, 116);
            panel(o(v->game_card_icons[i]), COMPANION_U5_UI_COLOR_GAME_CARD, 10,
                  COMPANION_U5_UI_COLOR_GAME_CARD, 0);
            lv_obj_set_size(o(v->game_card_icons[i]), 78, 27);
            lv_obj_align(o(v->game_card_icons[i]), LV_ALIGN_TOP_MID, 0, 3);
            lv_obj_align(o(v->game_card_labels[i]), LV_ALIGN_BOTTOM_MID, 0, -3);
        }
    } else if (f->page == COMPANION_U5_LVGL_PAGE_GAME) {
        render_game(v, f);
    }
    if (f->page == COMPANION_U5_LVGL_PAGE_GAME_MENU) {
        lv_obj_set_style_text_color(o(v->page_badge), col(C_BLUE), LV_PART_MAIN);
        lv_obj_set_style_text_color(o(v->game_title), col(C_TEXT), LV_PART_MAIN);
        lv_obj_set_style_text_font(o(v->game_title), &lv_font_montserrat_16, LV_PART_MAIN);
        lv_obj_set_pos(o(v->game_title), 22, 44);
        lv_label_set_text(o(v->game_subtitle),
                          "Touch games\nLive view for the selected capability.");
        lv_obj_set_pos(o(v->game_subtitle), 22, 64);
        hide(o(v->game_subtitle), false);
        for (unsigned i = 0U; i < GAME_COUNT; i++) {
            lv_obj_set_style_border_color(o(v->game_cards[i]), col(C_PINK), LV_PART_MAIN);
            lv_obj_set_style_border_opa(o(v->game_cards[i]), LV_OPA_50, LV_PART_MAIN);
            lv_obj_align(o(v->game_card_labels[i]), LV_ALIGN_BOTTOM_MID, 0, -8);
        }
    }
    if (f->page == COMPANION_U5_LVGL_PAGE_FACE) {
        hide(o(v->face_panel), false);
        hide(o(v->left_eye), false);
        hide(o(v->right_eye), false);
        hide(o(v->mouth), false);
        status_rail(v, f);
        lv_label_set_text(o(v->page_hint), "");
    }
    /* Gestures remain discoverable through touch regions; the product surface
     * intentionally has no persistent instructional copy. */
    hide(o(v->page_hint), true);
    hide(o(v->pin_hint), f->page != COMPANION_U5_LVGL_PAGE_PIN);
    hide(o(v->back_button),
         !(f->page == COMPANION_U5_LVGL_PAGE_DETAIL ||
           f->page == COMPANION_U5_LVGL_PAGE_GAME_MENU || f->page == COMPANION_U5_LVGL_PAGE_GAME ||
           f->page == COMPANION_U5_LVGL_PAGE_PIN));
    memcpy(&v->last_frame, f, sizeof(*f));
    v->frame_cache_valid = true;
    lv_obj_invalidate(o(v->screen));
    return true;
}

bool companion_u5_lvgl_target_view_set_game_snapshot(companion_u5_lvgl_target_view_t *v,
                                                     const companion_u5_ui_game_snapshot_t *s) {
    if (v == NULL || s == NULL || !s->valid) {
        return false;
    }
    memcpy(&v->game_snapshot, s, sizeof(v->game_snapshot));
    /* A game tick changes data outside the immutable LVGL frame. Make the
     * next update consume the new snapshot instead of retaining the old page. */
    v->frame_cache_valid = false;
    return true;
}
static lv_area_t eye_draw_bounds(lv_obj_t *eye) {
    lv_area_t bounds;
    const lv_coord_t extension = _lv_obj_get_ext_draw_size(eye);
    lv_obj_get_coords(eye, &bounds);
    lv_area_increase(&bounds, extension, extension);
    return bounds;
}

static void invalidate_eye_bounds(companion_u5_lvgl_target_view_t *v, const lv_area_t *bounds) {
    lv_obj_t *panel_obj = o(v->face_panel);
    lv_area_t visible = *bounds;
    if (!lv_obj_area_is_visible(panel_obj, &visible)) {
        return;
    }
    /* LVGL 8.3's object invalidation adds 5 px even without a transform.
     * These fixed-position eyes already include their complete draw extension.
     * Keep the general clipping/transform path for any changed hierarchy. */
    if (lv_obj_get_parent(panel_obj) == o(v->screen) &&
        lv_obj_has_flag(panel_obj, LV_OBJ_FLAG_OVERFLOW_VISIBLE) &&
        _lv_obj_get_layer_type(panel_obj) != LV_LAYER_TYPE_TRANSFORM &&
        _lv_obj_get_layer_type(o(v->screen)) != LV_LAYER_TYPE_TRANSFORM) {
        _lv_inv_area(lv_obj_get_disp(panel_obj), bounds);
    } else {
        lv_obj_invalidate_area(panel_obj, bounds);
    }
}

static void update_face_eyes(companion_u5_lvgl_target_view_t *v,
                             const companion_u5_lvgl_face_geometry_t *geometry, lv_coord_t height,
                             lv_coord_t y, bool pose_style_changed) {
    lv_obj_t *eyes[] = {o(v->left_eye), o(v->right_eye)};
    lv_area_t old_bounds[2];
    lv_disp_t *display = lv_obj_get_disp(o(v->face_panel));

    /* These eyes use fixed coordinates under a fixed-size panel and do not
     * participate in a layout manager. Refresh only their local geometry so
     * animation never walks the complete screen object tree. The panel refresh
     * also makes the first animation safe before LVGL's first display pass has
     * drained the boot-time layout invalidation. */
    lv_obj_refr_size(o(v->face_panel));
    lv_obj_refr_pos(o(v->face_panel));
    for (size_t index = 0U; index < 2U; ++index) {
        lv_obj_refr_size(eyes[index]);
        lv_obj_refr_pos(eyes[index]);
    }
    for (size_t index = 0U; index < 2U; ++index) {
        old_bounds[index] = eye_draw_bounds(eyes[index]);
    }
    lv_disp_enable_invalidation(display, false);
    /* Style setters otherwise mark the screen layout dirty. The eye's
     * fixed-size local refresh below is the complete equivalent needed here;
     * retain the normal style-refresh state for all other UI work. */
    lv_obj_enable_style_refresh(false);
    for (size_t index = 0U; index < 2U; ++index) {
        lv_obj_set_height(eyes[index], height);
        lv_obj_set_y(eyes[index], y);
        if (pose_style_changed) {
            lv_obj_set_width(eyes[index], geometry->eye_width);
            lv_obj_set_style_radius(eyes[index], geometry->eye_radius, LV_PART_MAIN);
            lv_obj_set_style_bg_color(eyes[index], col(geometry->eye_color), LV_PART_MAIN);
        }
        lv_obj_refr_size(eyes[index]);
        lv_obj_refr_pos(eyes[index]);
    }
    lv_obj_enable_style_refresh(true);
    lv_disp_enable_invalidation(display, true);
    for (size_t index = 0U; index < 2U; ++index) {
        const lv_area_t updated = eye_draw_bounds(eyes[index]);
        lv_area_t dirty;
        _lv_area_join(&dirty, &old_bounds[index], &updated);
        invalidate_eye_bounds(v, &dirty);
    }
}

bool companion_u5_lvgl_target_view_animate(companion_u5_lvgl_target_view_t *v,
                                           const companion_u5_lvgl_frame_t *f, uint32_t now_ms) {
    if (v == NULL || f == NULL || !v->initialized)
        return false;
    if (f->page != COMPANION_U5_LVGL_PAGE_FACE)
        return true;
    const companion_u5_lvgl_face_geometry_t geometry =
        companion_u5_lvgl_face_geometry(v->face_pose);
    const uint32_t breathe_phase = now_ms % 3600U;
    const lv_coord_t breathe_offset = breathe_phase < 1800U
                                          ? (lv_coord_t)(breathe_phase / 600U)
                                          : (lv_coord_t)((3600U - breathe_phase) / 600U);
    const uint32_t blink_phase = now_ms % 5000U;
    const bool blink = blink_phase >= 3200U && blink_phase < 3500U;
    const lv_coord_t eye_height = blink ? 6 : geometry.eye_height;
    const lv_coord_t eye_y =
        blink ? (lv_coord_t)geometry.eye_y + ((lv_coord_t)geometry.eye_height - 6) / 2
              : (lv_coord_t)geometry.eye_y + breathe_offset;
    /* The UI task runs every 10 ms, but neither facial geometry nor colour
     * changes at that cadence.  Invalidating the entire face panel on every
     * tick forces an otherwise idle 184x128 RGB565 DMA transfer and starves
     * FT6336 sampling behind the single draw buffer.  Key the redraw to the
     * actual visible pose: three breath positions plus blink transitions. */
    const uint32_t animation_key =
        ((uint32_t)v->face_pose << 16U) | ((uint32_t)eye_height << 8U) | (uint32_t)eye_y;
    if (v->face_animation_key_valid && v->last_face_animation_key == animation_key) {
        return true;
    }
    const bool pose_style_changed = !v->face_animation_key_valid ||
                                    (v->last_face_animation_key >> 16U) != (uint32_t)v->face_pose;
    update_face_eyes(v, &geometry, eye_height, eye_y, pose_style_changed);
    v->last_face_animation_key = animation_key;
    v->face_animation_key_valid = true;
    companion_u5_lvgl_render_attribution_record_animation(&v->render_attribution, f->page,
                                                          f->menu_item);
    return true;
}
bool companion_u5_lvgl_target_view_take_event(companion_u5_lvgl_target_view_t *v,
                                              companion_u5_lvgl_touch_event_t *event) {
    if (v == NULL || event == NULL || !v->initialized ||
        v->pending_event == COMPANION_U5_LVGL_TOUCH_NONE)
        return false;
    *event = v->pending_event;
    v->pending_event = COMPANION_U5_LVGL_TOUCH_NONE;
    return true;
}
