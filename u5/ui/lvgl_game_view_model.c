#include "lvgl_game_view_model.h"

#include "fixed_game_apps.h"

#include <string.h>

#define GAME_BOARD_X (22U)
#define GAME_BOARD_Y (88U)
#define GAME_BOARD_WIDTH (184U)
#define GAME_BOARD_HEIGHT (92U)
#define GAME_BOARD_INSET (4U)

static bool dimensions_match_game(companion_u5_lvgl_game_t game, uint8_t width, uint8_t height) {
    switch (game) {
    case COMPANION_U5_LVGL_GAME_SNAKE:
        return width == COMPANION_U5_FIXED_SNAKE_WIDTH && height == COMPANION_U5_FIXED_SNAKE_HEIGHT;
    default:
        return false;
    }
}

bool companion_u5_lvgl_game_view_project(const companion_u5_ui_game_snapshot_t *snapshot,
                                         companion_u5_lvgl_game_view_model_t *model) {
    uint16_t cell_count;

    if (model == NULL) {
        return false;
    }
    *model = (companion_u5_lvgl_game_view_model_t){0};
    if (snapshot == NULL || !snapshot->valid || snapshot->state > COMPANION_U5_FIXED_GAME_FAULT ||
        !dimensions_match_game(snapshot->game, snapshot->width, snapshot->height)) {
        return false;
    }
    cell_count = (uint16_t)snapshot->width * snapshot->height;
    if (cell_count == 0U || cell_count > COMPANION_U5_UI_GAME_SNAPSHOT_CAPACITY) {
        return false;
    }

    model->valid = true;
    model->game = snapshot->game;
    model->state = snapshot->state;
    model->width = snapshot->width;
    model->height = snapshot->height;
    model->cell_count = cell_count;
    model->score = snapshot->score;
    (void)memcpy(model->cells, snapshot->cells, cell_count);
    return true;
}

bool companion_u5_lvgl_game_board_geometry(uint16_t width, uint16_t height,
                                           companion_u5_lvgl_game_board_geometry_t *geometry) {
    if (geometry == NULL || width == 0U || height == 0U || width > 64U || height > 64U)
        return false;
    geometry->x = (int16_t)GAME_BOARD_X;
    geometry->y = (int16_t)GAME_BOARD_Y;
    geometry->width = (uint16_t)GAME_BOARD_WIDTH;
    geometry->height = (uint16_t)GAME_BOARD_HEIGHT;
    return true;
}

bool companion_u5_lvgl_game_cell_geometry(const companion_u5_lvgl_game_view_model_t *model,
                                          uint16_t cell,
                                          companion_u5_lvgl_game_board_geometry_t *geometry) {
    companion_u5_lvgl_game_board_geometry_t board;
    uint16_t usable_width;
    uint16_t usable_height;
    uint16_t cell_width;
    uint16_t cell_height;
    if (model == NULL || geometry == NULL || !model->valid || cell >= model->cell_count ||
        !companion_u5_lvgl_game_board_geometry(model->width, model->height, &board))
        return false;
    usable_width = (uint16_t)(board.width - 2U * GAME_BOARD_INSET);
    usable_height = (uint16_t)(board.height - 2U * GAME_BOARD_INSET);
    cell_width = (uint16_t)(usable_width / model->width);
    cell_height = (uint16_t)(usable_height / model->height);
    if (cell_width < 2U || cell_height < 2U)
        return false;
    geometry->x = (int16_t)(board.x + GAME_BOARD_INSET + (cell % model->width) * cell_width);
    geometry->y = (int16_t)(board.y + GAME_BOARD_INSET + (cell / model->width) * cell_height);
    geometry->width = (uint16_t)(cell_width - 1U);
    geometry->height = (uint16_t)(cell_height - 1U);
    return true;
}

bool companion_u5_lvgl_game_board_changed(const companion_u5_lvgl_game_view_model_t *previous,
                                          const companion_u5_lvgl_game_view_model_t *next) {
    uint16_t cell;
    if (previous == NULL || next == NULL || !previous->valid || !next->valid ||
        previous->width != next->width || previous->height != next->height ||
        previous->state != next->state || previous->score != next->score)
        return true;
    for (cell = 0U; cell < previous->cell_count; ++cell)
        if (previous->cells[cell] != next->cells[cell])
            return true;
    return false;
}

companion_u5_lvgl_touch_event_t companion_u5_lvgl_game_control_event(uint8_t button_index) {
    if (button_index >= 5U) {
        return COMPANION_U5_LVGL_TOUCH_NONE;
    }
    if (button_index == 4U)
        return COMPANION_U5_LVGL_TOUCH_GAME_INPUT_PAUSE;
    return (companion_u5_lvgl_touch_event_t)((unsigned)COMPANION_U5_LVGL_TOUCH_GAME_INPUT_UP +
                                             button_index);
}
