#ifndef COMPANION_U5_FIXED_GAME_APPS_H
#define COMPANION_U5_FIXED_GAME_APPS_H

#include "game_runtime.h"

#include <stdbool.h>
#include <stdint.h>

#define COMPANION_U5_FIXED_SNAKE_WIDTH (16U)
#define COMPANION_U5_FIXED_SNAKE_HEIGHT (12U)
#define COMPANION_U5_FIXED_SNAKE_MAX_BODY (32U)
#define COMPANION_U5_FIXED_SOKOBAN_WIDTH (8U)
#define COMPANION_U5_FIXED_SOKOBAN_HEIGHT (8U)
#define COMPANION_U5_FIXED_TETRIS_WIDTH (10U)
#define COMPANION_U5_FIXED_TETRIS_HEIGHT (20U)
#define COMPANION_U5_FIXED_GAME_MAX_EVENTS (64U)

typedef enum {
    COMPANION_U5_FIXED_GAME_NONE = 0,
    COMPANION_U5_FIXED_GAME_SNAKE,
    /* Reserved compatibility values; selection is rejected. */
    COMPANION_U5_FIXED_GAME_SOKOBAN,
    COMPANION_U5_FIXED_GAME_TETRIS
} companion_u5_fixed_game_id_t;

typedef enum {
    COMPANION_U5_FIXED_GAME_IDLE = 0,
    COMPANION_U5_FIXED_GAME_READY,
    COMPANION_U5_FIXED_GAME_RUNNING,
    COMPANION_U5_FIXED_GAME_OVER,
    COMPANION_U5_FIXED_GAME_PAUSED,
    COMPANION_U5_FIXED_GAME_FAULT
} companion_u5_fixed_game_state_t;

typedef enum {
    COMPANION_U5_FIXED_GAME_INPUT_NONE = 0,
    COMPANION_U5_FIXED_GAME_INPUT_UP,
    COMPANION_U5_FIXED_GAME_INPUT_DOWN,
    COMPANION_U5_FIXED_GAME_INPUT_LEFT,
    COMPANION_U5_FIXED_GAME_INPUT_RIGHT,
    COMPANION_U5_FIXED_GAME_INPUT_ROTATE,
    COMPANION_U5_FIXED_GAME_INPUT_DROP,
    COMPANION_U5_FIXED_GAME_INPUT_PAUSE
} companion_u5_fixed_game_input_t;

typedef struct {
    companion_u5_fixed_game_id_t id;
    companion_u5_fixed_game_state_t state;
    uint32_t score;
    uint32_t elapsed_ms;

    uint8_t snake_body[COMPANION_U5_FIXED_SNAKE_MAX_BODY];
    uint8_t snake_length;
    uint8_t snake_direction;
    uint8_t snake_food;
    uint32_t snake_rng;
    /* Legacy storage is retained only for ABI/source compatibility and is never activated. */
    uint8_t sokoban_tiles[COMPANION_U5_FIXED_SOKOBAN_WIDTH * COMPANION_U5_FIXED_SOKOBAN_HEIGHT];
    uint8_t sokoban_player;
    uint8_t sokoban_boxes[2];
    uint8_t sokoban_goals[2];
    uint8_t tetris_well[COMPANION_U5_FIXED_TETRIS_WIDTH * COMPANION_U5_FIXED_TETRIS_HEIGHT];
    uint8_t tetris_piece;
    uint8_t tetris_rotation;
    int8_t tetris_x;
    int8_t tetris_y;
    uint32_t tetris_piece_index;
} companion_u5_fixed_game_t;

/** Owner: U5 game task. Initializes a stopped, unselected fixed-game object. */
void companion_u5_fixed_game_init(companion_u5_fixed_game_t *game);

/** Owner: U5 game task. Selects one built-in game without I/O or allocation. */
bool companion_u5_fixed_game_select(companion_u5_fixed_game_t *game,
                                    companion_u5_fixed_game_id_t id);

/** Owner: U5 game task. Starts the selected game from its deterministic initial state. */
bool companion_u5_fixed_game_start(companion_u5_fixed_game_t *game);

/** Owner: U5 touch/game task. Applies one bounded abstract input. */
bool companion_u5_fixed_game_input(companion_u5_fixed_game_t *game,
                                   companion_u5_fixed_game_input_t input);

/** Owner: U5 game scheduler. Advances bounded timers and game state. */
bool companion_u5_fixed_game_tick(companion_u5_fixed_game_t *game, uint32_t elapsed_ms);

/** Returns the deterministic movement interval for the current score. */
uint32_t companion_u5_fixed_game_tick_interval_ms(const companion_u5_fixed_game_t *game);

/** Owner: U5 UI task. Emits at most COMPANION_U5_FIXED_GAME_MAX_EVENTS safe draw/state events. */
bool companion_u5_fixed_game_render(const companion_u5_fixed_game_t *game,
                                    companion_u5_game_emit_fn emit, void *context);

#endif
