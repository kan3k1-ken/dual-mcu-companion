#include "u5_task_model.h"

#include <stddef.h>

static bool running(const companion_u5_task_model_t *model) {
    return model != NULL && model->state == COMPANION_U5_TASK_STATE_RUNNING;
}

bool companion_u5_task_model_init(companion_u5_task_model_t *model) {
    if (model == NULL)
        return false;
    *model = (companion_u5_task_model_t){
        .tasks =
            {
                {.id = COMPANION_U5_TASK_RUNTIME,
                 .priority = COMPANION_U5_RUNTIME_TASK_PRIORITY,
                 .stack_words = COMPANION_U5_RUNTIME_STACK_WORDS,
                 .cadence_ms = COMPANION_U5_RUNTIME_PERIOD_MS,
                 .static_storage = true},
                {.id = COMPANION_U5_TASK_UI,
                 .priority = COMPANION_U5_UI_TASK_PRIORITY,
                 .stack_words = COMPANION_U5_UI_STACK_WORDS,
                 .cadence_ms = COMPANION_U5_UI_PERIOD_MS,
                 .static_storage = true},
                {.id = COMPANION_U5_TASK_PERSISTENCE,
                 .priority = COMPANION_U5_PERSISTENCE_TASK_PRIORITY,
                 .stack_words = COMPANION_U5_PERSISTENCE_STACK_WORDS,
                 .cadence_ms = COMPANION_U5_PERSISTENCE_PERIOD_MS,
                 .static_storage = true},
            },
        .lvgl_owner = COMPANION_U5_TASK_UI,
        .task_count = COMPANION_U5_TASK_COUNT,
        .state = COMPANION_U5_TASK_STATE_RUNNING,
        .pending_touch = COMPANION_U5_TOUCH_NONE,
    };
    return true;
}

bool companion_u5_task_model_publish_snapshot(companion_u5_task_model_t *model,
                                              const companion_u5_task_snapshot_t *snapshot) {
    if (!running(model) || snapshot == NULL)
        return false;
    model->latest_snapshot = *snapshot;
    model->snapshot_pending = true;
    return true;
}

bool companion_u5_task_model_take_snapshot(companion_u5_task_model_t *model,
                                           companion_u5_task_snapshot_t *snapshot) {
    if (!running(model) || snapshot == NULL || !model->snapshot_pending)
        return false;
    *snapshot = model->latest_snapshot;
    model->snapshot_pending = false;
    return true;
}

bool companion_u5_task_model_admit_touch(companion_u5_task_model_t *model,
                                         companion_u5_task_touch_t touch) {
    if (!running(model) || touch <= COMPANION_U5_TOUCH_NONE ||
        touch > COMPANION_U5_TOUCH_RELEASED || model->touch_pending)
        return false;
    model->pending_touch = touch;
    model->touch_pending = true;
    return true;
}

companion_u5_task_touch_t companion_u5_task_model_take_touch(companion_u5_task_model_t *model) {
    companion_u5_task_touch_t touch;
    if (!running(model) || !model->touch_pending)
        return COMPANION_U5_TOUCH_NONE;
    touch = model->pending_touch;
    model->pending_touch = COMPANION_U5_TOUCH_NONE;
    model->touch_pending = false;
    return touch;
}

void companion_u5_task_model_record_fault(companion_u5_task_model_t *model) {
    (void)companion_u5_task_model_set_state(model, COMPANION_U5_TASK_STATE_FAULTED);
}

void companion_u5_task_model_shutdown(companion_u5_task_model_t *model) {
    (void)companion_u5_task_model_set_state(model, COMPANION_U5_TASK_STATE_SHUTDOWN);
}

bool companion_u5_task_model_set_state(companion_u5_task_model_t *model,
                                       companion_u5_task_state_t state) {
    if (model == NULL || state > COMPANION_U5_TASK_STATE_SHUTDOWN)
        return false;
    model->state = state;
    if (state != COMPANION_U5_TASK_STATE_RUNNING) {
        model->snapshot_pending = false;
        model->pending_touch = COMPANION_U5_TOUCH_NONE;
        model->touch_pending = false;
    }
    return true;
}
