#ifndef COMPANION_U5_LVGL_GAME_VIEW_MODEL_H
#define COMPANION_U5_LVGL_GAME_VIEW_MODEL_H

#include "u5_ui_game_controller.h"

#include <stdbool.h>
#include <stdint.h>

/* Pure UI-task input projection. The LVGL object tree consumes this bounded
 * model so rendering cannot replace game facts with demonstration artwork. */
typedef struct {
    bool valid;
    companion_u5_lvgl_game_t game;
    companion_u5_fixed_game_state_t state;
    uint8_t width;
    uint8_t height;
    uint16_t cell_count;
    uint32_t score;
    uint8_t cells[COMPANION_U5_UI_GAME_SNAPSHOT_CAPACITY];
} companion_u5_lvgl_game_view_model_t;

typedef struct {
    int16_t x;
    int16_t y;
    uint16_t width;
    uint16_t height;
} companion_u5_lvgl_game_board_geometry_t;

bool companion_u5_lvgl_game_view_project(const companion_u5_ui_game_snapshot_t *snapshot,
                                         companion_u5_lvgl_game_view_model_t *model);

bool companion_u5_lvgl_game_board_geometry(uint16_t width, uint16_t height,
                                           companion_u5_lvgl_game_board_geometry_t *geometry);
bool companion_u5_lvgl_game_cell_geometry(const companion_u5_lvgl_game_view_model_t *model,
                                          uint16_t cell,
                                          companion_u5_lvgl_game_board_geometry_t *geometry);
bool companion_u5_lvgl_game_board_changed(const companion_u5_lvgl_game_view_model_t *previous,
                                          const companion_u5_lvgl_game_view_model_t *next);

/* Maps the fixed four-button game pad to one real controller direction. */
companion_u5_lvgl_touch_event_t companion_u5_lvgl_game_control_event(uint8_t button_index);

#endif
