#ifndef COMPANION_U5_GAME_RUNTIME_H
#define COMPANION_U5_GAME_RUNTIME_H

#include "game_policy.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    COMPANION_U5_GAME_IDLE = 0,
    COMPANION_U5_GAME_READY,
    COMPANION_U5_GAME_RUNNING,
    COMPANION_U5_GAME_PAUSED,
    COMPANION_U5_GAME_STOPPED,
    COMPANION_U5_GAME_FAULT
} companion_u5_game_state_t;

typedef enum {
    COMPANION_U5_GAME_EVENT_DRAW_RECT = 1,
    COMPANION_U5_GAME_EVENT_DRAW_TEXT,
    COMPANION_U5_GAME_EVENT_MOVE,
    COMPANION_U5_GAME_EVENT_SCORE,
    COMPANION_U5_GAME_EVENT_SOUND,
    COMPANION_U5_GAME_EVENT_GAME_OVER,
    COMPANION_U5_GAME_EVENT_CREATE_SPRITE,
    COMPANION_U5_GAME_EVENT_COLLISION,
    COMPANION_U5_GAME_EVENT_TOUCH,
    COMPANION_U5_GAME_EVENT_TIMER
} companion_u5_game_event_type_t;

typedef struct {
    companion_u5_game_event_type_t type;
    uint32_t value0;
    uint32_t value1;
    uint32_t value2;
    uint32_t value3;
} companion_u5_game_event_t;

typedef bool (*companion_u5_game_emit_fn)(const companion_u5_game_event_t *event, void *context);

typedef struct {
    /* Fixed staging owned by the U5 runtime; never retain a caller buffer after install. */
    uint8_t program[COMPANION_GAME_MAX_PROGRAM_BYTES];
    uint8_t assets[COMPANION_GAME_MAX_ASSET_BYTES];
} companion_u5_game_runtime_storage_t;

typedef struct {
    companion_u5_game_runtime_storage_t storage;
    companion_u5_game_state_t state;
    const uint8_t *program;
    size_t program_size;
    const uint8_t *assets;
    size_t asset_size;
    uint32_t package_id;
    uint32_t package_version;
    uint32_t capability_mask;
    size_t program_counter;
    uint32_t score;
    uint32_t steps_since_tick;
    bool condition;
    bool touch_pressed;
    uint16_t touch_x;
    uint16_t touch_y;
    bool collision_result;
    bool timer_active;
    uint32_t timer_id;
    uint32_t timer_remaining_ms;
} companion_u5_game_runtime_t;

/* A U5 game task should allocate this object in static/task-owned storage, not on a transient
 * call stack. Its bounded size is the declared game staging budget, not additional SD memory. */

/** Owner: U5 game task. Initializes a fail-closed, non-running runtime. */
void companion_u5_game_runtime_init(companion_u5_game_runtime_t *runtime);

/** Owner: U5 game task. Validates and installs an immutable package view. */
companion_game_status_t
companion_u5_game_runtime_install(companion_u5_game_runtime_t *runtime,
                                  const companion_game_manifest_t *manifest, const uint8_t *program,
                                  size_t program_size, const uint8_t *assets, size_t asset_size,
                                  companion_u5_game_policy_context_t *policy);

/** Owner: U5 game task. Lifecycle transitions never touch LVGL directly. */
bool companion_u5_game_runtime_start(companion_u5_game_runtime_t *runtime);
bool companion_u5_game_runtime_pause(companion_u5_game_runtime_t *runtime);
bool companion_u5_game_runtime_resume(companion_u5_game_runtime_t *runtime);
bool companion_u5_game_runtime_stop(companion_u5_game_runtime_t *runtime);
bool companion_u5_game_runtime_preempt(companion_u5_game_runtime_t *runtime);

/** Owner: U5 touch adapter. Latches one bounded touch fact for the next READ_TOUCH opcode. */
bool companion_u5_game_runtime_set_touch(companion_u5_game_runtime_t *runtime, bool pressed,
                                         uint16_t x, uint16_t y);

/** Owner: U5 display/input adapter. Latches one bounded collision result for a game query. */
bool companion_u5_game_runtime_set_collision_result(companion_u5_game_runtime_t *runtime,
                                                    bool collided);

/** Owner: U5 game scheduler. Advances the single bounded timer without I/O or allocation. */
bool companion_u5_game_runtime_tick(companion_u5_game_runtime_t *runtime, uint32_t elapsed_ms);

/** Owner: U5 game task. Executes at most step_budget instructions and emits safe draw/state events.
 */
companion_game_status_t companion_u5_game_runtime_step(companion_u5_game_runtime_t *runtime,
                                                       uint32_t step_budget,
                                                       companion_u5_game_emit_fn emit,
                                                       void *emit_context);

#endif
