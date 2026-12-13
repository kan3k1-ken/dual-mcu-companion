#include "game_runtime.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

static uint16_t companion_u5_game_u16_le(const uint8_t *bytes) {
    return (uint16_t)((uint16_t)bytes[0] | ((uint16_t)bytes[1] << 8U));
}

static bool companion_u5_game_emit(companion_u5_game_emit_fn emit, void *emit_context,
                                   companion_u5_game_event_type_t type, uint32_t value0,
                                   uint32_t value1, uint32_t value2, uint32_t value3) {
    companion_u5_game_event_t event = {
        .type = type,
        .value0 = value0,
        .value1 = value1,
        .value2 = value2,
        .value3 = value3,
    };

    return (emit != NULL) && emit(&event, emit_context);
}

void companion_u5_game_runtime_init(companion_u5_game_runtime_t *runtime) {
    if (runtime == NULL) {
        return;
    }
    *runtime = (companion_u5_game_runtime_t){0};
    runtime->state = COMPANION_U5_GAME_IDLE;
}

companion_game_status_t
companion_u5_game_runtime_install(companion_u5_game_runtime_t *runtime,
                                  const companion_game_manifest_t *manifest, const uint8_t *program,
                                  size_t program_size, const uint8_t *assets, size_t asset_size,
                                  companion_u5_game_policy_context_t *policy) {
    companion_game_status_t status;

    if ((runtime == NULL) || (manifest == NULL) || (policy == NULL)) {
        return COMPANION_GAME_INVALID_ARGUMENT;
    }
    if ((runtime->state == COMPANION_U5_GAME_RUNNING) ||
        (runtime->state == COMPANION_U5_GAME_PAUSED)) {
        return COMPANION_GAME_INVALID_ARGUMENT;
    }
    status = companion_u5_game_policy_accept(manifest, program, program_size, assets, asset_size,
                                             policy);
    if (status != COMPANION_GAME_OK) {
        return status;
    }
    (void)memmove(runtime->storage.program, program, program_size);
    if (asset_size != 0U) {
        (void)memmove(runtime->storage.assets, assets, asset_size);
    }
    runtime->program = runtime->storage.program;
    runtime->program_size = program_size;
    runtime->assets = runtime->storage.assets;
    runtime->asset_size = asset_size;
    runtime->package_id = manifest->package_id;
    runtime->package_version = manifest->package_version;
    runtime->capability_mask = manifest->capability_mask;
    runtime->program_counter = 0U;
    runtime->score = 0U;
    runtime->steps_since_tick = 0U;
    runtime->condition = false;
    runtime->timer_active = false;
    runtime->timer_id = 0U;
    runtime->timer_remaining_ms = 0U;
    runtime->state = COMPANION_U5_GAME_READY;
    return COMPANION_GAME_OK;
}

bool companion_u5_game_runtime_start(companion_u5_game_runtime_t *runtime) {
    if ((runtime == NULL) || (runtime->program == NULL) ||
        ((runtime->state != COMPANION_U5_GAME_READY) &&
         (runtime->state != COMPANION_U5_GAME_STOPPED))) {
        return false;
    }
    runtime->program_counter = 0U;
    runtime->steps_since_tick = 0U;
    runtime->condition = false;
    runtime->timer_active = false;
    runtime->timer_id = 0U;
    runtime->timer_remaining_ms = 0U;
    runtime->state = COMPANION_U5_GAME_RUNNING;
    return true;
}

bool companion_u5_game_runtime_pause(companion_u5_game_runtime_t *runtime) {
    if ((runtime == NULL) || (runtime->state != COMPANION_U5_GAME_RUNNING)) {
        return false;
    }
    runtime->state = COMPANION_U5_GAME_PAUSED;
    return true;
}

bool companion_u5_game_runtime_resume(companion_u5_game_runtime_t *runtime) {
    if ((runtime == NULL) || (runtime->state != COMPANION_U5_GAME_PAUSED)) {
        return false;
    }
    runtime->state = COMPANION_U5_GAME_RUNNING;
    return true;
}

bool companion_u5_game_runtime_stop(companion_u5_game_runtime_t *runtime) {
    if ((runtime == NULL) || ((runtime->state != COMPANION_U5_GAME_READY) &&
                              (runtime->state != COMPANION_U5_GAME_RUNNING) &&
                              (runtime->state != COMPANION_U5_GAME_PAUSED))) {
        return false;
    }
    runtime->program_counter = 0U;
    runtime->state = COMPANION_U5_GAME_STOPPED;
    return true;
}

bool companion_u5_game_runtime_preempt(companion_u5_game_runtime_t *runtime) {
    return companion_u5_game_runtime_stop(runtime);
}

bool companion_u5_game_runtime_set_touch(companion_u5_game_runtime_t *runtime, bool pressed,
                                         uint16_t x, uint16_t y) {
    if (runtime == NULL) {
        return false;
    }
    runtime->touch_pressed = pressed;
    runtime->touch_x = x;
    runtime->touch_y = y;
    return true;
}

bool companion_u5_game_runtime_set_collision_result(companion_u5_game_runtime_t *runtime,
                                                    bool collided) {
    if (runtime == NULL) {
        return false;
    }
    runtime->collision_result = collided;
    return true;
}

bool companion_u5_game_runtime_tick(companion_u5_game_runtime_t *runtime, uint32_t elapsed_ms) {
    if (runtime == NULL) {
        return false;
    }
    if (!runtime->timer_active) {
        return true;
    }
    if (elapsed_ms >= runtime->timer_remaining_ms) {
        runtime->timer_remaining_ms = 0U;
        runtime->timer_active = false;
        runtime->condition = true;
    } else {
        runtime->timer_remaining_ms -= elapsed_ms;
    }
    return true;
}

static bool companion_u5_game_jump_target(const companion_u5_game_runtime_t *runtime, size_t offset,
                                          size_t *target) {
    uint16_t value;

    if ((runtime == NULL) || (target == NULL) || (offset + 2U >= runtime->program_size)) {
        return false;
    }
    value = companion_u5_game_u16_le(&runtime->program[offset + 1U]);
    if ((size_t)value >= runtime->program_size) {
        return false;
    }
    *target = (size_t)value;
    return true;
}

companion_game_status_t companion_u5_game_runtime_step(companion_u5_game_runtime_t *runtime,
                                                       uint32_t step_budget,
                                                       companion_u5_game_emit_fn emit,
                                                       void *emit_context) {
    uint32_t step;

    if ((runtime == NULL) || (emit == NULL) || (step_budget == 0U)) {
        return COMPANION_GAME_INVALID_ARGUMENT;
    }
    if (runtime->state != COMPANION_U5_GAME_RUNNING) {
        return COMPANION_GAME_INVALID_ARGUMENT;
    }
    for (step = 0U; (step < step_budget) && (runtime->state == COMPANION_U5_GAME_RUNNING); ++step) {
        uint8_t opcode;
        size_t width;
        size_t next_counter;

        if (runtime->program_counter >= runtime->program_size) {
            runtime->state = COMPANION_U5_GAME_FAULT;
            return COMPANION_GAME_INVALID_OPERAND;
        }
        opcode = runtime->program[runtime->program_counter];
        width = companion_game_opcode_width(opcode);
        if ((width == 0U) || (width > (runtime->program_size - runtime->program_counter))) {
            runtime->state = COMPANION_U5_GAME_FAULT;
            return COMPANION_GAME_INVALID_OPERAND;
        }
        next_counter = runtime->program_counter + width;
        switch (opcode) {
        case COMPANION_GAME_OP_CREATE_SPRITE:
            if (!companion_u5_game_emit(
                    emit, emit_context, COMPANION_U5_GAME_EVENT_CREATE_SPRITE,
                    companion_u5_game_u16_le(&runtime->program[runtime->program_counter + 1U]), 0U,
                    0U, 0U)) {
                runtime->state = COMPANION_U5_GAME_FAULT;
                return COMPANION_GAME_INVALID_ARGUMENT;
            }
            break;
        case COMPANION_GAME_OP_DRAW_RECT:
            if (!companion_u5_game_emit(
                    emit, emit_context, COMPANION_U5_GAME_EVENT_DRAW_RECT,
                    companion_u5_game_u16_le(&runtime->program[runtime->program_counter + 1U]),
                    companion_u5_game_u16_le(&runtime->program[runtime->program_counter + 3U]),
                    companion_u5_game_u16_le(&runtime->program[runtime->program_counter + 5U]),
                    companion_u5_game_u16_le(&runtime->program[runtime->program_counter + 7U]))) {
                runtime->state = COMPANION_U5_GAME_FAULT;
                return COMPANION_GAME_INVALID_ARGUMENT;
            }
            break;
        case COMPANION_GAME_OP_DRAW_TEXT:
            if (!companion_u5_game_emit(
                    emit, emit_context, COMPANION_U5_GAME_EVENT_DRAW_TEXT,
                    companion_u5_game_u16_le(&runtime->program[runtime->program_counter + 1U]), 0U,
                    0U, 0U)) {
                runtime->state = COMPANION_U5_GAME_FAULT;
                return COMPANION_GAME_INVALID_ARGUMENT;
            }
            break;
        case COMPANION_GAME_OP_MOVE:
            if (!companion_u5_game_emit(
                    emit, emit_context, COMPANION_U5_GAME_EVENT_MOVE,
                    runtime->program[runtime->program_counter + 1U],
                    companion_u5_game_u16_le(&runtime->program[runtime->program_counter + 2U]),
                    companion_u5_game_u16_le(&runtime->program[runtime->program_counter + 4U]),
                    0U)) {
                runtime->state = COMPANION_U5_GAME_FAULT;
                return COMPANION_GAME_INVALID_ARGUMENT;
            }
            break;
        case COMPANION_GAME_OP_SET_SCORE:
            runtime->score =
                companion_u5_game_u16_le(&runtime->program[runtime->program_counter + 1U]);
            runtime->condition = runtime->score != 0U;
            if (!companion_u5_game_emit(emit, emit_context, COMPANION_U5_GAME_EVENT_SCORE,
                                        runtime->score, 0U, 0U, 0U)) {
                runtime->state = COMPANION_U5_GAME_FAULT;
                return COMPANION_GAME_INVALID_ARGUMENT;
            }
            break;
        case COMPANION_GAME_OP_PLAY_EFFECT:
            if ((runtime->capability_mask & COMPANION_GAME_CAP_SOUND_EVENT) == 0U ||
                !companion_u5_game_emit(emit, emit_context, COMPANION_U5_GAME_EVENT_SOUND,
                                        runtime->program[runtime->program_counter + 1U], 0U, 0U,
                                        0U)) {
                runtime->state = COMPANION_U5_GAME_FAULT;
                return COMPANION_GAME_INVALID_CAPABILITY;
            }
            break;
        case COMPANION_GAME_OP_JUMP:
            if (!companion_u5_game_jump_target(runtime, runtime->program_counter, &next_counter)) {
                runtime->state = COMPANION_U5_GAME_FAULT;
                return COMPANION_GAME_INVALID_OPERAND;
            }
            break;
        case COMPANION_GAME_OP_BRANCH:
            if (runtime->condition &&
                !companion_u5_game_jump_target(runtime, runtime->program_counter, &next_counter)) {
                runtime->state = COMPANION_U5_GAME_FAULT;
                return COMPANION_GAME_INVALID_OPERAND;
            }
            break;
        case COMPANION_GAME_OP_END_GAME:
            if (!companion_u5_game_emit(emit, emit_context, COMPANION_U5_GAME_EVENT_GAME_OVER,
                                        runtime->score, 0U, 0U, 0U)) {
                runtime->state = COMPANION_U5_GAME_FAULT;
                return COMPANION_GAME_INVALID_ARGUMENT;
            }
            runtime->state = COMPANION_U5_GAME_STOPPED;
            break;
        case COMPANION_GAME_OP_COLLISION_TEST:
            runtime->condition = runtime->collision_result;
            if (!companion_u5_game_emit(
                    emit, emit_context, COMPANION_U5_GAME_EVENT_COLLISION,
                    companion_u5_game_u16_le(&runtime->program[runtime->program_counter + 1U]),
                    runtime->collision_result ? 1U : 0U, 0U, 0U)) {
                runtime->state = COMPANION_U5_GAME_FAULT;
                return COMPANION_GAME_INVALID_ARGUMENT;
            }
            break;
        case COMPANION_GAME_OP_READ_TOUCH:
            runtime->condition = runtime->touch_pressed;
            if (!companion_u5_game_emit(emit, emit_context, COMPANION_U5_GAME_EVENT_TOUCH,
                                        runtime->program[runtime->program_counter + 1U],
                                        runtime->touch_x, runtime->touch_y,
                                        runtime->touch_pressed ? 1U : 0U)) {
                runtime->state = COMPANION_U5_GAME_FAULT;
                return COMPANION_GAME_INVALID_ARGUMENT;
            }
            break;
        case COMPANION_GAME_OP_SET_TIMER:
            runtime->timer_id =
                companion_u5_game_u16_le(&runtime->program[runtime->program_counter + 1U]);
            runtime->timer_remaining_ms =
                companion_u5_game_u16_le(&runtime->program[runtime->program_counter + 3U]);
            runtime->timer_active = runtime->timer_remaining_ms != 0U;
            runtime->condition = false;
            if (!companion_u5_game_emit(emit, emit_context, COMPANION_U5_GAME_EVENT_TIMER,
                                        runtime->timer_id, runtime->timer_remaining_ms, 0U, 0U)) {
                runtime->state = COMPANION_U5_GAME_FAULT;
                return COMPANION_GAME_INVALID_ARGUMENT;
            }
            break;
        default:
            runtime->state = COMPANION_U5_GAME_FAULT;
            return COMPANION_GAME_INVALID_OPCODE;
        }
        runtime->program_counter = next_counter;
        if (runtime->steps_since_tick < UINT32_MAX) {
            ++runtime->steps_since_tick;
        }
    }
    return COMPANION_GAME_OK;
}
