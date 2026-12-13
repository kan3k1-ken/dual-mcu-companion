#include "u5_ui_game_controller.h"

#include <string.h>

typedef struct {
    companion_u5_ui_game_snapshot_t *snapshot;
} companion_u5_ui_game_render_context_t;

static bool map_game(companion_u5_lvgl_game_t game, companion_u5_fixed_game_id_t *fixed_game) {
    if (fixed_game == NULL) {
        return false;
    }
    switch (game) {
    case COMPANION_U5_LVGL_GAME_SNAKE:
        *fixed_game = COMPANION_U5_FIXED_GAME_SNAKE;
        return true;
    default:
        return false;
    }
}

static bool set_dimensions(companion_u5_ui_game_snapshot_t *snapshot,
                           companion_u5_lvgl_game_t game) {
    if (snapshot == NULL) {
        return false;
    }
    switch (game) {
    case COMPANION_U5_LVGL_GAME_SNAKE:
        snapshot->width = COMPANION_U5_FIXED_SNAKE_WIDTH;
        snapshot->height = COMPANION_U5_FIXED_SNAKE_HEIGHT;
        return true;
    default:
        return false;
    }
}

static bool collect_render_event(const companion_u5_game_event_t *event, void *context) {
    companion_u5_ui_game_render_context_t *render_context =
        (companion_u5_ui_game_render_context_t *)context;
    companion_u5_ui_game_snapshot_t *snapshot;

    if (event == NULL || render_context == NULL || render_context->snapshot == NULL) {
        return false;
    }
    snapshot = render_context->snapshot;
    if (event->type == COMPANION_U5_GAME_EVENT_DRAW_RECT) {
        if (event->value2 == 0U && event->value3 == 0U) {
            (void)memset(snapshot->cells, 0, sizeof(snapshot->cells));
            snapshot->active_cells = 0U;
            return true;
        }
        if (event->value2 != 1U || event->value0 >= snapshot->width ||
            event->value1 >= snapshot->height) {
            return false;
        }
        const uint16_t index = (uint16_t)(event->value1 * snapshot->width + event->value0);
        if (index >= COMPANION_U5_UI_GAME_SNAPSHOT_CAPACITY) {
            return false;
        }
        if (snapshot->cells[index] == 0U && event->value3 != 0U) {
            ++snapshot->active_cells;
        }
        snapshot->cells[index] = (uint8_t)event->value3;
        return true;
    }
    if (event->type == COMPANION_U5_GAME_EVENT_SCORE) {
        snapshot->score = event->value0;
        return true;
    }
    return event->type == COMPANION_U5_GAME_EVENT_GAME_OVER;
}

static bool map_input(companion_u5_lvgl_touch_event_t event,
                      companion_u5_fixed_game_input_t *input) {
    if (input == NULL) {
        return false;
    }
    switch (event) {
    case COMPANION_U5_LVGL_TOUCH_GAME_INPUT_UP:
        *input = COMPANION_U5_FIXED_GAME_INPUT_UP;
        return true;
    case COMPANION_U5_LVGL_TOUCH_GAME_INPUT_DOWN:
        *input = COMPANION_U5_FIXED_GAME_INPUT_DOWN;
        return true;
    case COMPANION_U5_LVGL_TOUCH_GAME_INPUT_LEFT:
        *input = COMPANION_U5_FIXED_GAME_INPUT_LEFT;
        return true;
    case COMPANION_U5_LVGL_TOUCH_GAME_INPUT_RIGHT:
        *input = COMPANION_U5_FIXED_GAME_INPUT_RIGHT;
        return true;
    case COMPANION_U5_LVGL_TOUCH_GAME_INPUT_PAUSE:
        *input = COMPANION_U5_FIXED_GAME_INPUT_PAUSE;
        return true;
    default:
        return false;
    }
}

void companion_u5_ui_game_controller_init(companion_u5_ui_game_controller_t *controller) {
    if (controller == NULL) {
        return;
    }
    companion_u5_fixed_game_init(&controller->game);
    controller->active = false;
}

bool companion_u5_ui_game_controller_select(companion_u5_ui_game_controller_t *controller,
                                            companion_u5_lvgl_game_t game) {
    companion_u5_fixed_game_id_t fixed_game;

    if (controller == NULL || !map_game(game, &fixed_game)) {
        return false;
    }
    companion_u5_ui_game_controller_stop(controller);
    if (!companion_u5_fixed_game_select(&controller->game, fixed_game) ||
        !companion_u5_fixed_game_start(&controller->game)) {
        companion_u5_ui_game_controller_stop(controller);
        return false;
    }
    controller->active = true;
    return true;
}

bool companion_u5_ui_game_controller_input(companion_u5_ui_game_controller_t *controller,
                                           companion_u5_lvgl_touch_event_t event) {
    companion_u5_fixed_game_input_t input;

    if (controller == NULL || !controller->active || !map_input(event, &input)) {
        return false;
    }
    if (controller->game.state == COMPANION_U5_FIXED_GAME_OVER &&
        input == COMPANION_U5_FIXED_GAME_INPUT_PAUSE) {
        return companion_u5_fixed_game_start(&controller->game);
    }
    return companion_u5_fixed_game_input(&controller->game, input);
}

bool companion_u5_ui_game_controller_tick(companion_u5_ui_game_controller_t *controller,
                                          uint32_t elapsed_ms) {
    if (controller == NULL || !controller->active || elapsed_ms > 1000U) {
        return false;
    }
    if (controller->game.state == COMPANION_U5_FIXED_GAME_OVER) {
        return true;
    }
    return companion_u5_fixed_game_tick(&controller->game, elapsed_ms);
}

void companion_u5_ui_game_controller_stop(companion_u5_ui_game_controller_t *controller) {
    if (controller == NULL) {
        return;
    }
    companion_u5_fixed_game_init(&controller->game);
    controller->active = false;
}

bool companion_u5_ui_game_controller_snapshot(const companion_u5_ui_game_controller_t *controller,
                                              companion_u5_ui_game_snapshot_t *snapshot) {
    companion_u5_ui_game_render_context_t render_context;

    if (controller == NULL || snapshot == NULL || !controller->active) {
        return false;
    }
    (void)memset(snapshot, 0, sizeof(*snapshot));
    snapshot->game = (companion_u5_lvgl_game_t)controller->game.id;
    snapshot->state = controller->game.state;
    if (!set_dimensions(snapshot, snapshot->game)) {
        return false;
    }
    snapshot->score = controller->game.score;
    render_context.snapshot = snapshot;
    if (!companion_u5_fixed_game_render(&controller->game, collect_render_event, &render_context)) {
        (void)memset(snapshot, 0, sizeof(*snapshot));
        return false;
    }
    snapshot->valid = true;
    return true;
}
