#include "fixed_game_apps.h"

#include <stddef.h>
#include <string.h>

#define COMPANION_SNAKE_TICK_MS (160U)
#define COMPANION_SNAKE_MIN_TICK_MS (100U)
#define COMPANION_SNAKE_SPEED_STEP_SCORE (100U)
#define COMPANION_SNAKE_SPEED_STEP_MS (10U)

static bool game_id_valid(companion_u5_fixed_game_id_t id) {
    return id == COMPANION_U5_FIXED_GAME_SNAKE;
}

static bool direction_valid(companion_u5_fixed_game_input_t input) {
    return input >= COMPANION_U5_FIXED_GAME_INPUT_UP &&
           input <= COMPANION_U5_FIXED_GAME_INPUT_RIGHT;
}

static uint8_t snake_cell(uint8_t x, uint8_t y) {
    return (uint8_t)(((uint16_t)y * COMPANION_U5_FIXED_SNAKE_WIDTH) + x);
}

static uint8_t snake_x(uint8_t cell) { return (uint8_t)(cell % COMPANION_U5_FIXED_SNAKE_WIDTH); }
static uint8_t snake_y(uint8_t cell) { return (uint8_t)(cell / COMPANION_U5_FIXED_SNAKE_WIDTH); }

static bool emit_event(companion_u5_game_emit_fn emit, void *context, uint32_t *count,
                       companion_u5_game_event_type_t type, uint32_t value0, uint32_t value1,
                       uint32_t value2, uint32_t value3) {
    if (emit == NULL || count == NULL || *count >= COMPANION_U5_FIXED_GAME_MAX_EVENTS)
        return false;
    companion_u5_game_event_t event = {
        .type = type, .value0 = value0, .value1 = value1, .value2 = value2, .value3 = value3};
    if (!emit(&event, context))
        return false;
    ++*count;
    return true;
}

static void reset_snake(companion_u5_fixed_game_t *game) {
    (void)memset(game->snake_body, 0, sizeof(game->snake_body));
    game->snake_body[0] = snake_cell(6U, 6U);
    game->snake_body[1] = snake_cell(5U, 6U);
    game->snake_body[2] = snake_cell(4U, 6U);
    game->snake_length = 3U;
    game->snake_direction = COMPANION_U5_FIXED_GAME_INPUT_RIGHT;
    game->snake_food = snake_cell(10U, 6U);
    game->snake_rng = 0xACE1U;
}

void companion_u5_fixed_game_init(companion_u5_fixed_game_t *game) {
    if (game == NULL)
        return;
    (void)memset(game, 0, sizeof(*game));
    game->state = COMPANION_U5_FIXED_GAME_IDLE;
}

bool companion_u5_fixed_game_select(companion_u5_fixed_game_t *game,
                                    companion_u5_fixed_game_id_t id) {
    if (game == NULL || !game_id_valid(id) || game->state == COMPANION_U5_FIXED_GAME_RUNNING ||
        game->state == COMPANION_U5_FIXED_GAME_PAUSED)
        return false;
    game->id = id;
    game->score = 0U;
    game->elapsed_ms = 0U;
    reset_snake(game);
    game->state = COMPANION_U5_FIXED_GAME_READY;
    return true;
}

bool companion_u5_fixed_game_start(companion_u5_fixed_game_t *game) {
    if (game == NULL || game->id != COMPANION_U5_FIXED_GAME_SNAKE ||
        (game->state != COMPANION_U5_FIXED_GAME_READY &&
         game->state != COMPANION_U5_FIXED_GAME_OVER))
        return false;
    game->score = 0U;
    game->elapsed_ms = 0U;
    reset_snake(game);
    game->state = COMPANION_U5_FIXED_GAME_RUNNING;
    return true;
}

uint32_t companion_u5_fixed_game_tick_interval_ms(const companion_u5_fixed_game_t *game) {
    uint32_t reduction;
    if (game == NULL) {
        return COMPANION_SNAKE_TICK_MS;
    }
    reduction = (game->score / COMPANION_SNAKE_SPEED_STEP_SCORE) * COMPANION_SNAKE_SPEED_STEP_MS;
    if (reduction > (COMPANION_SNAKE_TICK_MS - COMPANION_SNAKE_MIN_TICK_MS)) {
        reduction = COMPANION_SNAKE_TICK_MS - COMPANION_SNAKE_MIN_TICK_MS;
    }
    return COMPANION_SNAKE_TICK_MS - reduction;
}

static bool snake_contains(const companion_u5_fixed_game_t *game, uint8_t cell, uint8_t count) {
    for (uint8_t index = 0U; index < count; ++index)
        if (game->snake_body[index] == cell)
            return true;
    return false;
}

static void choose_food(companion_u5_fixed_game_t *game) {
    for (uint8_t tries = 0U; tries < 16U; ++tries) {
        game->snake_rng = (game->snake_rng >> 1U) ^ ((game->snake_rng & 1U) != 0U ? 0xB400U : 0U);
        uint8_t candidate = (uint8_t)(game->snake_rng % (COMPANION_U5_FIXED_SNAKE_WIDTH *
                                                         COMPANION_U5_FIXED_SNAKE_HEIGHT));
        if (!snake_contains(game, candidate, game->snake_length)) {
            game->snake_food = candidate;
            return;
        }
    }
    game->snake_food = snake_cell(1U, 1U);
}

static bool snake_move(companion_u5_fixed_game_t *game) {
    int16_t x = snake_x(game->snake_body[0]);
    int16_t y = snake_y(game->snake_body[0]);
    switch (game->snake_direction) {
    case COMPANION_U5_FIXED_GAME_INPUT_UP:
        --y;
        break;
    case COMPANION_U5_FIXED_GAME_INPUT_DOWN:
        ++y;
        break;
    case COMPANION_U5_FIXED_GAME_INPUT_LEFT:
        --x;
        break;
    case COMPANION_U5_FIXED_GAME_INPUT_RIGHT:
        ++x;
        break;
    default:
        return false;
    }
    if (x < 0 || y < 0 || x >= (int16_t)COMPANION_U5_FIXED_SNAKE_WIDTH ||
        y >= (int16_t)COMPANION_U5_FIXED_SNAKE_HEIGHT) {
        game->state = COMPANION_U5_FIXED_GAME_OVER;
        return true;
    }
    uint8_t next = snake_cell((uint8_t)x, (uint8_t)y);
    bool grows = next == game->snake_food;
    if (snake_contains(game, next,
                       grows ? game->snake_length : (uint8_t)(game->snake_length - 1U))) {
        game->state = COMPANION_U5_FIXED_GAME_OVER;
        return true;
    }
    if (grows && game->snake_length < COMPANION_U5_FIXED_SNAKE_MAX_BODY)
        ++game->snake_length;
    for (uint8_t index = (uint8_t)(game->snake_length - 1U); index > 0U; --index)
        game->snake_body[index] = game->snake_body[index - 1U];
    game->snake_body[0] = next;
    if (grows) {
        game->score += 10U;
        choose_food(game);
    }
    return true;
}

bool companion_u5_fixed_game_input(companion_u5_fixed_game_t *game,
                                   companion_u5_fixed_game_input_t input) {
    if (game == NULL || game->id != COMPANION_U5_FIXED_GAME_SNAKE ||
        (game->state != COMPANION_U5_FIXED_GAME_RUNNING &&
         game->state != COMPANION_U5_FIXED_GAME_PAUSED) ||
        input == COMPANION_U5_FIXED_GAME_INPUT_NONE)
        return false;
    if (input == COMPANION_U5_FIXED_GAME_INPUT_PAUSE) {
        game->state = game->state == COMPANION_U5_FIXED_GAME_PAUSED
                          ? COMPANION_U5_FIXED_GAME_RUNNING
                          : COMPANION_U5_FIXED_GAME_PAUSED;
        return true;
    }
    if (game->state == COMPANION_U5_FIXED_GAME_PAUSED) {
        return false;
    }
    if (!direction_valid(input))
        return false;
    bool reverse = (game->snake_direction == COMPANION_U5_FIXED_GAME_INPUT_UP &&
                    input == COMPANION_U5_FIXED_GAME_INPUT_DOWN) ||
                   (game->snake_direction == COMPANION_U5_FIXED_GAME_INPUT_DOWN &&
                    input == COMPANION_U5_FIXED_GAME_INPUT_UP) ||
                   (game->snake_direction == COMPANION_U5_FIXED_GAME_INPUT_LEFT &&
                    input == COMPANION_U5_FIXED_GAME_INPUT_RIGHT) ||
                   (game->snake_direction == COMPANION_U5_FIXED_GAME_INPUT_RIGHT &&
                    input == COMPANION_U5_FIXED_GAME_INPUT_LEFT);
    if (!reverse)
        game->snake_direction = (uint8_t)input;
    return true;
}

bool companion_u5_fixed_game_tick(companion_u5_fixed_game_t *game, uint32_t elapsed_ms) {
    uint8_t steps = 0U;
    if (game == NULL || (game->state != COMPANION_U5_FIXED_GAME_RUNNING &&
                         game->state != COMPANION_U5_FIXED_GAME_PAUSED))
        return false;
    if (game->state == COMPANION_U5_FIXED_GAME_PAUSED)
        return true;
    if (UINT32_MAX - game->elapsed_ms < elapsed_ms)
        return false;
    game->elapsed_ms += elapsed_ms;
    const uint32_t tick_interval_ms = companion_u5_fixed_game_tick_interval_ms(game);
    while (game->elapsed_ms >= tick_interval_ms && steps < 8U &&
           game->state == COMPANION_U5_FIXED_GAME_RUNNING) {
        game->elapsed_ms -= tick_interval_ms;
        (void)snake_move(game);
        ++steps;
    }
    return true;
}

bool companion_u5_fixed_game_render(const companion_u5_fixed_game_t *game,
                                    companion_u5_game_emit_fn emit, void *context) {
    uint32_t count = 0U;
    if (game == NULL || emit == NULL || game->id != COMPANION_U5_FIXED_GAME_SNAKE ||
        game->state == COMPANION_U5_FIXED_GAME_IDLE)
        return false;
    if (!emit_event(emit, context, &count, COMPANION_U5_GAME_EVENT_DRAW_RECT, 0U, 0U, 0U, 0U))
        return false;
    for (uint8_t index = 0U; index < game->snake_length; ++index)
        if (!emit_event(emit, context, &count, COMPANION_U5_GAME_EVENT_DRAW_RECT,
                        snake_x(game->snake_body[index]), snake_y(game->snake_body[index]), 1U, 1U))
            return false;
    if (!emit_event(emit, context, &count, COMPANION_U5_GAME_EVENT_DRAW_RECT,
                    snake_x(game->snake_food), snake_y(game->snake_food), 1U, 2U) ||
        !emit_event(emit, context, &count, COMPANION_U5_GAME_EVENT_SCORE, game->score, 0U, 0U, 0U))
        return false;
    return game->state != COMPANION_U5_FIXED_GAME_OVER ||
           emit_event(emit, context, &count, COMPANION_U5_GAME_EVENT_GAME_OVER, game->score, 0U, 0U,
                      0U);
}
