#ifndef COMPANION_U5_UI_GAME_CONTROLLER_H
#define COMPANION_U5_UI_GAME_CONTROLLER_H

#include "fixed_game_apps.h"
#include "lvgl_ui.h"

#include <stdbool.h>
#include <stdint.h>

#define COMPANION_U5_UI_GAME_SNAPSHOT_CAPACITY 200U

typedef struct {
    bool valid;
    companion_u5_lvgl_game_t game;
    companion_u5_fixed_game_state_t state;
    uint8_t width;
    uint8_t height;
    uint16_t active_cells;
    uint32_t score;
    uint8_t cells[COMPANION_U5_UI_GAME_SNAPSHOT_CAPACITY];
} companion_u5_ui_game_snapshot_t;

typedef struct {
    companion_u5_fixed_game_t game;
    bool active;
} companion_u5_ui_game_controller_t;

void companion_u5_ui_game_controller_init(companion_u5_ui_game_controller_t *controller);
bool companion_u5_ui_game_controller_select(companion_u5_ui_game_controller_t *controller,
                                            companion_u5_lvgl_game_t game);
bool companion_u5_ui_game_controller_input(companion_u5_ui_game_controller_t *controller,
                                           companion_u5_lvgl_touch_event_t event);
bool companion_u5_ui_game_controller_tick(companion_u5_ui_game_controller_t *controller,
                                          uint32_t elapsed_ms);
void companion_u5_ui_game_controller_stop(companion_u5_ui_game_controller_t *controller);
bool companion_u5_ui_game_controller_snapshot(const companion_u5_ui_game_controller_t *controller,
                                              companion_u5_ui_game_snapshot_t *snapshot);

#endif
