#ifndef COMPANION_U5_FREERTOS_RUNTIME_H
#define COMPANION_U5_FREERTOS_RUNTIME_H

#include "u5_task_model.h"
#include "u5_ui_deadline_trace.h"

#include <stdbool.h>
#include <stdint.h>

typedef bool (*companion_u5_runtime_task_step_fn)(void *context, uint32_t now_ms);
typedef bool (*companion_u5_ui_task_step_fn)(void *context, uint32_t now_ms);
typedef bool (*companion_u5_persistence_task_step_fn)(void *context, uint32_t now_ms);
typedef bool (*companion_u5_task_watchdog_refresh_fn)(void *context);

typedef struct {
    uint32_t runtime_stack_min_free_words;
    uint32_t ui_stack_min_free_words;
    uint32_t persistence_stack_min_free_words;
    uint32_t runtime_deadline_misses;
    uint32_t ui_deadline_misses;
    companion_u5_ui_deadline_trace_t ui_deadline_trace;
    uint32_t runtime_work_ticks_last;
    uint32_t runtime_work_ticks_max;
    uint32_t ui_work_ticks_last;
    uint32_t ui_work_ticks_max;
    uint32_t runtime_release_lateness_ticks_last;
    uint32_t runtime_release_lateness_ticks_max;
    uint32_t ui_release_lateness_ticks_last;
    uint32_t ui_release_lateness_ticks_max;
    uint32_t runtime_work_overrun_ticks_last;
    uint32_t runtime_work_overrun_ticks_max;
    uint32_t ui_work_overrun_ticks_last;
    uint32_t ui_work_overrun_ticks_max;
    uint32_t lvgl_handler_ticks_last;
    uint32_t lvgl_handler_ticks_max;
    uint32_t watchdog_starvations;
} companion_u5_freertos_observability_t;

typedef struct {
    companion_u5_task_model_t model;
    bool scheduler_started;
    companion_u5_runtime_task_step_fn runtime_step;
    companion_u5_ui_task_step_fn ui_step;
    companion_u5_persistence_task_step_fn persistence_step;
    void *context;
    uint32_t last_runtime_ms;
    uint32_t last_ui_ms;
    uint32_t recoverable_step_faults;
    companion_u5_task_watchdog_refresh_fn watchdog_refresh;
    void *watchdog_context;
} companion_u5_freertos_runtime_t;

bool companion_u5_freertos_runtime_init(companion_u5_freertos_runtime_t *runtime);
bool companion_u5_freertos_runtime_start(companion_u5_freertos_runtime_t *runtime);
bool companion_u5_freertos_runtime_bind(companion_u5_freertos_runtime_t *runtime,
                                        companion_u5_runtime_task_step_fn runtime_step,
                                        companion_u5_ui_task_step_fn ui_step, void *context);
bool companion_u5_freertos_runtime_bind_persistence(
    companion_u5_freertos_runtime_t *runtime,
    companion_u5_persistence_task_step_fn persistence_step);
bool companion_u5_freertos_runtime_bind_watchdog(companion_u5_freertos_runtime_t *runtime,
                                                 companion_u5_task_watchdog_refresh_fn refresh,
                                                 void *context);
bool companion_u5_freertos_runtime_step(companion_u5_freertos_runtime_t *runtime, uint32_t now_ms);
/* Count only work that completed strictly after its next planned release.
 * Signed tick subtraction preserves this ordering across one 32-bit wrap. */
uint32_t companion_u5_freertos_runtime_deadline_miss_count(uint32_t current_count,
                                                           uint32_t completed_tick,
                                                           uint32_t deadline_tick);
uint32_t companion_u5_freertos_runtime_release_lateness_ticks(uint32_t started_tick,
                                                              uint32_t release_tick);
uint32_t companion_u5_freertos_runtime_work_overrun_ticks(uint32_t completed_tick,
                                                          uint32_t started_tick,
                                                          uint32_t period_ticks);
uint32_t companion_u5_freertos_runtime_next_wake_anchor(uint32_t scheduled_wake_tick,
                                                        uint32_t completed_tick,
                                                        uint32_t period_ticks);
void companion_u5_freertos_runtime_fault(companion_u5_freertos_runtime_t *runtime);
void companion_u5_freertos_runtime_record_recoverable_fault(
    companion_u5_freertos_runtime_t *runtime);
bool companion_u5_freertos_runtime_get_observability(
    const companion_u5_freertos_runtime_t *runtime,
    companion_u5_freertos_observability_t *observability);

#endif
