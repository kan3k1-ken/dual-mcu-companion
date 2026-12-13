#ifndef COMPANION_U5_LVGL_TARGET_VIEW_H
#define COMPANION_U5_LVGL_TARGET_VIEW_H

#include "lvgl_ui.h"
#include "lvgl_face_view_model.h"
#include "lvgl_render_attribution.h"
#include "u5_ui_game_controller.h"

#include <stdbool.h>

typedef struct {
    void *screen;
    void *page_background;
    void *top_bar;
    void *status_bar;
    void *battery_label;
    void *page_badge;
    void *page_hint;
    void *face_panel;
    void *pin_title;
    void *pin_dots[4];
    void *pin_keys[11];
    void *pin_key_labels[11];
    void *pin_hint;
    void *left_eye;
    void *right_eye;
    void *mouth;
    void *safety_label;
    void *network_label;
    void *privacy_label;
    void *environment_label;
    void *battery_fill;
    void *battery_percent;
    void *menu_label;
    void *menu_cards[COMPANION_U5_LVGL_MENU_COUNT];
    void *menu_card_icons[COMPANION_U5_LVGL_MENU_COUNT];
    void *menu_card_kickers[COMPANION_U5_LVGL_MENU_COUNT];
    void *menu_card_titles[COMPANION_U5_LVGL_MENU_COUNT];
    void *menu_card_subtitles[COMPANION_U5_LVGL_MENU_COUNT];
    void *detail_title;
    void *detail_subtitle;
    void *detail_body;
    void *detail_heading;
    void *detail_pill_labels[4];
    void *detail_pill_titles[4];
    void *control_buttons[4];
    void *control_labels[4];
    void *game_title;
    void *game_body;
    void *game_subtitle;
    void *game_board_heading;
    void *game_cards[3];
    void *game_card_icons[3];
    void *game_card_labels[3];
    void *game_board;
    void *game_board_cells[COMPANION_U5_UI_GAME_SNAPSHOT_CAPACITY];
    void *game_control_buttons[5];
    void *game_control_labels[5];
    void *back_button;
    void *language_english_button;
    void *language_english_label;
    void *language_chinese_button;
    void *language_chinese_label;
    companion_u5_lvgl_touch_event_t pending_event;
    companion_u5_lvgl_menu_item_t menu_item;
    companion_u5_lvgl_page_t background_page;
    uint32_t animation_started_ms;
    uint32_t last_face_animation_key;
    bool animation_started;
    bool face_animation_key_valid;
    bool initialized;
    bool frame_cache_valid;
    companion_u5_lvgl_frame_t last_frame;
    companion_u5_ui_game_snapshot_t game_snapshot;
    companion_u5_lvgl_face_pose_t face_pose;
    companion_u5_lvgl_render_attribution_t render_attribution;
    char detail_buffer[256];
} companion_u5_lvgl_target_view_t;

/* UI-task only. These calls allocate a fixed LVGL object tree during boot,
 * retain no frame pointer, perform no I/O, and never run from an ISR. */
bool companion_u5_lvgl_target_view_init(companion_u5_lvgl_target_view_t *view);
bool companion_u5_lvgl_target_view_update(companion_u5_lvgl_target_view_t *view,
                                          const companion_u5_lvgl_frame_t *frame);
bool companion_u5_lvgl_target_view_set_game_snapshot(
    companion_u5_lvgl_target_view_t *view, const companion_u5_ui_game_snapshot_t *snapshot);
bool companion_u5_lvgl_target_view_animate(companion_u5_lvgl_target_view_t *view,
                                           const companion_u5_lvgl_frame_t *frame, uint32_t now_ms);
/* UI-task only: LVGL object callbacks publish one semantic event for the
 * caller to consume. They never mutate the UI frame or application state. */
bool companion_u5_lvgl_target_view_take_event(companion_u5_lvgl_target_view_t *view,
                                              companion_u5_lvgl_touch_event_t *event);

#endif
