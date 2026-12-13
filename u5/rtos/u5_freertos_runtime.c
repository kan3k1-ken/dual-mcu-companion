#include "u5_freertos_runtime.h"
#include "u5_fatal_fault_stage.h"
#include "u5_task_watchdog.h"

#include <stddef.h>

#if defined(COMPANION_U5_FREERTOS_KERNEL_AVAILABLE) && COMPANION_U5_FREERTOS_KERNEL_AVAILABLE
extern volatile uint32_t g_u5_freertos_scheduler_ready;
extern volatile uint32_t g_u5_ui_task_cycles;
extern volatile uint32_t g_u5_lvgl_handler_entries;
extern volatile uint32_t g_u5_lvgl_handler_exits;
extern volatile uint32_t g_u5_runtime_failure_stage;
extern volatile uint32_t g_u5_runtime_task_fault;
extern volatile uint32_t g_u5_fault_pc;
extern volatile uint32_t g_u5_lcd_flush_wait_ticks_accum_last;
extern volatile uint32_t g_u5_lcd_flush_wait_ticks_accum_current;
#endif

#if defined(COMPANION_U5_FREERTOS_KERNEL_AVAILABLE) && COMPANION_U5_FREERTOS_KERNEL_AVAILABLE
#include "FreeRTOS.h"
#include "task.h"
#include "lvgl.h"
#endif

/* The target build binds these fixed storage objects to xTaskCreateStatic
 * when the complete reviewed kernel integration is enabled. Keeping the
 * storage in this owned module prevents accidental dynamic task creation. */
#if defined(COMPANION_U5_FREERTOS_KERNEL_AVAILABLE) && COMPANION_U5_FREERTOS_KERNEL_AVAILABLE
static StackType_t g_runtime_stack[COMPANION_U5_RUNTIME_STACK_WORDS];
static StackType_t g_ui_stack[COMPANION_U5_UI_STACK_WORDS];
static StackType_t g_persistence_stack[COMPANION_U5_PERSISTENCE_STACK_WORDS];
#else
static uint32_t g_runtime_stack[COMPANION_U5_RUNTIME_STACK_WORDS];
static uint32_t g_ui_stack[COMPANION_U5_UI_STACK_WORDS];
static uint32_t g_persistence_stack[COMPANION_U5_PERSISTENCE_STACK_WORDS];
#endif

static bool elapsed(uint32_t now_ms, uint32_t previous_ms, uint32_t period_ms) {
    return (uint32_t)(now_ms - previous_ms) >= period_ms;
}

uint32_t companion_u5_freertos_runtime_deadline_miss_count(uint32_t current_count,
                                                           uint32_t completed_tick,
                                                           uint32_t deadline_tick) {
    if ((int32_t)(completed_tick - deadline_tick) > 0 && current_count != UINT32_MAX) {
        return current_count + 1U;
    }
    return current_count;
}

uint32_t companion_u5_freertos_runtime_release_lateness_ticks(uint32_t started_tick,
                                                              uint32_t release_tick) {
    const int32_t lateness = (int32_t)(started_tick - release_tick);
    return lateness > 0 ? (uint32_t)lateness : 0U;
}

uint32_t companion_u5_freertos_runtime_work_overrun_ticks(uint32_t completed_tick,
                                                          uint32_t started_tick,
                                                          uint32_t period_ticks) {
    const uint32_t elapsed_ticks = completed_tick - started_tick;
    return elapsed_ticks > period_ticks ? elapsed_ticks - period_ticks : 0U;
}

uint32_t companion_u5_freertos_runtime_next_wake_anchor(uint32_t scheduled_wake_tick,
                                                        uint32_t completed_tick,
                                                        uint32_t period_ticks) {
    const uint32_t deadline_tick = scheduled_wake_tick + period_ticks;

    return (int32_t)(completed_tick - deadline_tick) > 0 ? completed_tick : scheduled_wake_tick;
}

bool companion_u5_freertos_runtime_bind(companion_u5_freertos_runtime_t *runtime,
                                        companion_u5_runtime_task_step_fn runtime_step,
                                        companion_u5_ui_task_step_fn ui_step, void *context) {
    if (runtime == NULL || runtime_step == NULL || ui_step == NULL)
        return false;
    runtime->runtime_step = runtime_step;
    runtime->ui_step = ui_step;
    runtime->context = context;
    return true;
}

bool companion_u5_freertos_runtime_bind_persistence(
    companion_u5_freertos_runtime_t *runtime,
    companion_u5_persistence_task_step_fn persistence_step) {
    if (runtime == NULL || persistence_step == NULL)
        return false;
    runtime->persistence_step = persistence_step;
    return true;
}

bool companion_u5_freertos_runtime_bind_watchdog(companion_u5_freertos_runtime_t *runtime,
                                                 companion_u5_task_watchdog_refresh_fn refresh,
                                                 void *context) {
    if (runtime == NULL || refresh == NULL) {
        return false;
    }
    runtime->watchdog_refresh = refresh;
    runtime->watchdog_context = context;
    return true;
}

bool companion_u5_freertos_runtime_step(companion_u5_freertos_runtime_t *runtime, uint32_t now_ms) {
    if (runtime == NULL || runtime->model.state != COMPANION_U5_TASK_STATE_RUNNING ||
        runtime->runtime_step == NULL || runtime->ui_step == NULL)
        return false;
    if (elapsed(now_ms, runtime->last_runtime_ms, COMPANION_U5_RUNTIME_PERIOD_MS)) {
        if (!runtime->runtime_step(runtime->context, now_ms))
            return false;
        runtime->last_runtime_ms = now_ms;
    }
    if (elapsed(now_ms, runtime->last_ui_ms, COMPANION_U5_UI_PERIOD_MS)) {
        if (!runtime->ui_step(runtime->context, now_ms))
            return false;
        runtime->last_ui_ms = now_ms;
    }
    return true;
}

#if defined(COMPANION_U5_FREERTOS_KERNEL_AVAILABLE) && COMPANION_U5_FREERTOS_KERNEL_AVAILABLE
static StaticTask_t g_runtime_tcb;
static StaticTask_t g_ui_tcb;
static StaticTask_t g_persistence_tcb;
static volatile uint32_t g_runtime_stack_min_free_words;
static volatile uint32_t g_ui_stack_min_free_words;
static volatile uint32_t g_persistence_stack_min_free_words;
static volatile uint32_t g_runtime_deadline_misses;
static volatile uint32_t g_ui_deadline_misses;
static volatile companion_u5_ui_deadline_trace_t g_ui_deadline_trace;
static volatile uint32_t g_runtime_work_ticks_last;
static volatile uint32_t g_runtime_work_ticks_max;
static volatile uint32_t g_ui_work_ticks_last;
static volatile uint32_t g_ui_work_ticks_max;
static volatile uint32_t g_runtime_release_lateness_ticks_last;
static volatile uint32_t g_runtime_release_lateness_ticks_max;
static volatile uint32_t g_ui_release_lateness_ticks_last;
static volatile uint32_t g_ui_release_lateness_ticks_max;
static volatile uint32_t g_runtime_work_overrun_ticks_last;
static volatile uint32_t g_runtime_work_overrun_ticks_max;
static volatile uint32_t g_ui_work_overrun_ticks_last;
static volatile uint32_t g_ui_work_overrun_ticks_max;
static volatile uint32_t g_lvgl_handler_ticks_last;
static volatile uint32_t g_lvgl_handler_ticks_max;
static volatile uint32_t g_runtime_task_epoch;
static volatile uint32_t g_ui_task_epoch;
static companion_u5_task_watchdog_t g_task_watchdog;

static void record_deadline_miss(volatile uint32_t *counter, TickType_t completed_tick,
                                 TickType_t deadline_tick) {
    if (counter != NULL) {
        *counter = companion_u5_freertos_runtime_deadline_miss_count(
            *counter, (uint32_t)completed_tick, (uint32_t)deadline_tick);
    }
}

static void record_work_ticks(volatile uint32_t *last, volatile uint32_t *maximum,
                              TickType_t started_tick, TickType_t completed_tick) {
    const uint32_t elapsed_ticks = (uint32_t)(completed_tick - started_tick);

    if (last != NULL) {
        *last = elapsed_ticks;
    }
    if (maximum != NULL && elapsed_ticks > *maximum) {
        *maximum = elapsed_ticks;
    }
}

static void record_metric(volatile uint32_t *last, volatile uint32_t *maximum, uint32_t value) {
    if (last != NULL) {
        *last = value;
    }
    if (maximum != NULL && value > *maximum) {
        *maximum = value;
    }
}

static void record_task_watchdog(companion_u5_freertos_runtime_t *runtime, uint32_t now_ms) {
    const companion_u5_task_watchdog_action_t action = companion_u5_task_watchdog_step(
        &g_task_watchdog, now_ms, g_runtime_task_epoch, g_ui_task_epoch);

    if ((action == COMPANION_U5_TASK_WATCHDOG_START_AND_REFRESH ||
         action == COMPANION_U5_TASK_WATCHDOG_REFRESH) &&
        runtime->watchdog_refresh != NULL) {
        (void)runtime->watchdog_refresh(runtime->watchdog_context);
    }
}

static void companion_u5_freertos_panic(companion_u5_freertos_runtime_t *runtime,
                                        companion_u5_fatal_fault_t fault) {
    if (runtime != NULL) {
        companion_u5_freertos_runtime_fault(runtime);
    }
    g_u5_runtime_task_fault = 1U;
    g_u5_runtime_failure_stage = companion_u5_fatal_fault_stage(fault);
    taskDISABLE_INTERRUPTS();
    for (;;) {
    }
}

void companion_u5_freertos_assert_failed(void) {
    /* OpenOCD already exports g_u5_fault_pc. Preserve the exact configASSERT
     * callsite before the existing non-returning panic path masks the stack. */
    g_u5_fault_pc = companion_u5_fatal_fault_callsite((uintptr_t)__builtin_return_address(0));
    companion_u5_freertos_panic(NULL, COMPANION_U5_FATAL_FAULT_ASSERT);
}

static void runtime_task(void *argument) {
    companion_u5_freertos_runtime_t *runtime = argument;
    TickType_t wake = xTaskGetTickCount();

    /* Let the UI task publish and flush its bootstrap frame before the first
     * sensor, storage, and safety acquisition can take the higher-priority
     * runtime slot.  The normal 20 ms cadence starts from this same anchor. */
    vTaskDelayUntil(&wake, pdMS_TO_TICKS(COMPANION_U5_RUNTIME_PERIOD_MS));
    for (;;) {
        const TickType_t work_started_tick = xTaskGetTickCount();
        TickType_t work_completed_tick;

        if (runtime->runtime_step == NULL) {
            companion_u5_freertos_panic(runtime, COMPANION_U5_FATAL_FAULT_ASSERT);
        }
        if (!runtime->runtime_step(runtime->context,
                                   (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS))) {
            /* A peripheral or snapshot failure is recoverable at this task
             * boundary. Record it, skip this sample, and keep the scheduler
             * alive so the next bounded acquisition can recover. */
            companion_u5_freertos_runtime_record_recoverable_fault(runtime);
        }
        ++g_runtime_task_epoch;
        record_task_watchdog(runtime, (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS));
        work_completed_tick = xTaskGetTickCount();
        record_work_ticks(&g_runtime_work_ticks_last, &g_runtime_work_ticks_max, work_started_tick,
                          work_completed_tick);
        record_metric(&g_runtime_release_lateness_ticks_last, &g_runtime_release_lateness_ticks_max,
                      companion_u5_freertos_runtime_release_lateness_ticks(
                          (uint32_t)work_started_tick, (uint32_t)wake));
        record_metric(&g_runtime_work_overrun_ticks_last, &g_runtime_work_overrun_ticks_max,
                      companion_u5_freertos_runtime_work_overrun_ticks(
                          (uint32_t)work_completed_tick, (uint32_t)work_started_tick,
                          (uint32_t)pdMS_TO_TICKS(COMPANION_U5_RUNTIME_PERIOD_MS)));
        record_deadline_miss(&g_runtime_deadline_misses, work_completed_tick,
                             wake + pdMS_TO_TICKS(COMPANION_U5_RUNTIME_PERIOD_MS));
        wake = (TickType_t)companion_u5_freertos_runtime_next_wake_anchor(
            (uint32_t)wake, (uint32_t)work_completed_tick,
            (uint32_t)pdMS_TO_TICKS(COMPANION_U5_RUNTIME_PERIOD_MS));
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(COMPANION_U5_RUNTIME_PERIOD_MS));
        g_runtime_stack_min_free_words = uxTaskGetStackHighWaterMark(NULL);
    }
}

static void ui_task(void *argument) {
    companion_u5_freertos_runtime_t *runtime = argument;
    TickType_t wake = xTaskGetTickCount();
    for (;;) {
        const TickType_t work_started_tick = xTaskGetTickCount();
        TickType_t work_completed_tick;
        TickType_t handler_started_tick;
        TickType_t handler_completed_tick;

        g_u5_ui_task_cycles++;
        if (runtime->ui_step == NULL) {
            companion_u5_freertos_panic(runtime, COMPANION_U5_FATAL_FAULT_ASSERT);
        }
        if (!runtime->ui_step(runtime->context,
                              (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS))) {
            /* A stale input or transient display/I2C failure must not turn
             * into a permanent interrupt-disabled loop. Keep LVGL ownership
             * in this task, record the fault, and retry on the next cadence. */
            companion_u5_freertos_runtime_record_recoverable_fault(runtime);
        }
        g_u5_lvgl_handler_entries++;
        {
            handler_started_tick = xTaskGetTickCount();

            g_u5_lcd_flush_wait_ticks_accum_current = 0U;
            lv_timer_handler();
            handler_completed_tick = xTaskGetTickCount();
            record_work_ticks(&g_lvgl_handler_ticks_last, &g_lvgl_handler_ticks_max,
                              handler_started_tick, handler_completed_tick);
        }
        g_u5_lvgl_handler_exits++;
        ++g_ui_task_epoch;
        work_completed_tick = xTaskGetTickCount();
        record_work_ticks(&g_ui_work_ticks_last, &g_ui_work_ticks_max, work_started_tick,
                          work_completed_tick);
        record_metric(&g_ui_release_lateness_ticks_last, &g_ui_release_lateness_ticks_max,
                      companion_u5_freertos_runtime_release_lateness_ticks(
                          (uint32_t)work_started_tick, (uint32_t)wake));
        record_metric(&g_ui_work_overrun_ticks_last, &g_ui_work_overrun_ticks_max,
                      companion_u5_freertos_runtime_work_overrun_ticks(
                          (uint32_t)work_completed_tick, (uint32_t)work_started_tick,
                          (uint32_t)pdMS_TO_TICKS(COMPANION_U5_UI_PERIOD_MS)));
        record_deadline_miss(&g_ui_deadline_misses, work_completed_tick,
                             wake + pdMS_TO_TICKS(COMPANION_U5_UI_PERIOD_MS));
        (void)companion_u5_ui_deadline_trace_record(
            &g_ui_deadline_trace, (uint32_t)wake, (uint32_t)work_started_tick,
            (uint32_t)handler_started_tick, (uint32_t)handler_completed_tick,
            (uint32_t)work_completed_tick, (uint32_t)pdMS_TO_TICKS(COMPANION_U5_UI_PERIOD_MS),
            g_u5_lcd_flush_wait_ticks_accum_current);
        wake = (TickType_t)companion_u5_freertos_runtime_next_wake_anchor(
            (uint32_t)wake, (uint32_t)work_completed_tick,
            (uint32_t)pdMS_TO_TICKS(COMPANION_U5_UI_PERIOD_MS));
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(COMPANION_U5_UI_PERIOD_MS));
        g_ui_stack_min_free_words = uxTaskGetStackHighWaterMark(NULL);
    }
}

static void persistence_task(void *argument) {
    companion_u5_freertos_runtime_t *runtime = argument;
    TickType_t wake = xTaskGetTickCount();

    for (;;) {
        if (runtime->persistence_step == NULL ||
            !runtime->persistence_step(runtime->context,
                                       (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS))) {
            companion_u5_freertos_runtime_record_recoverable_fault(runtime);
        }
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(COMPANION_U5_PERSISTENCE_PERIOD_MS));
        g_persistence_stack_min_free_words = uxTaskGetStackHighWaterMark(NULL);
    }
}

void vApplicationMallocFailedHook(void) {
    companion_u5_freertos_panic(NULL, COMPANION_U5_FATAL_FAULT_MALLOC);
}

void vApplicationStackOverflowHook(TaskHandle_t task, char *task_name) {
    (void)task;
    (void)task_name;
    companion_u5_freertos_panic(NULL, COMPANION_U5_FATAL_FAULT_STACK_OVERFLOW);
}
#endif

bool companion_u5_freertos_runtime_init(companion_u5_freertos_runtime_t *runtime) {
    if (runtime == NULL)
        return false;
    *runtime = (companion_u5_freertos_runtime_t){0};
    runtime->last_runtime_ms = 0U;
    runtime->last_ui_ms = 0U;
    return companion_u5_task_model_init(&runtime->model);
}

bool companion_u5_freertos_runtime_start(companion_u5_freertos_runtime_t *runtime) {
    if (runtime == NULL || runtime->model.state != COMPANION_U5_TASK_STATE_RUNNING ||
        runtime->runtime_step == NULL || runtime->ui_step == NULL)
        return false;
    (void)g_runtime_stack;
    (void)g_ui_stack;
#if defined(COMPANION_U5_FREERTOS_KERNEL_AVAILABLE) && COMPANION_U5_FREERTOS_KERNEL_AVAILABLE
    if (!companion_u5_task_watchdog_init(&g_task_watchdog,
                                         &(const companion_u5_task_watchdog_config_t){1000U})) {
        companion_u5_freertos_runtime_fault(runtime);
        return false;
    }
    /* UI owns the LVGL state and is intentionally above the runtime task.
     * Sensor/storage I/O is bounded but can still consume a full bus timeout;
     * it must never make touch and display servicing wait behind that I/O. */
    if (runtime->persistence_step == NULL ||
        xTaskCreateStatic(runtime_task, "u5-runtime", COMPANION_U5_RUNTIME_STACK_WORDS, runtime,
                          COMPANION_U5_RUNTIME_TASK_PRIORITY, g_runtime_stack,
                          &g_runtime_tcb) == NULL ||
        xTaskCreateStatic(ui_task, "u5-ui", COMPANION_U5_UI_STACK_WORDS, runtime,
                          COMPANION_U5_UI_TASK_PRIORITY, g_ui_stack, &g_ui_tcb) == NULL ||
        xTaskCreateStatic(persistence_task, "u5-persist", COMPANION_U5_PERSISTENCE_STACK_WORDS,
                          runtime, COMPANION_U5_PERSISTENCE_TASK_PRIORITY, g_persistence_stack,
                          &g_persistence_tcb) == NULL) {
        companion_u5_freertos_runtime_fault(runtime);
        return false;
    }
    runtime->scheduler_started = true;
    g_u5_freertos_scheduler_ready = 1U;
    vTaskStartScheduler();
    runtime->scheduler_started = false;
    return false;
#endif
    runtime->scheduler_started = true;
    return true;
}

void companion_u5_freertos_runtime_fault(companion_u5_freertos_runtime_t *runtime) {
    if (runtime != NULL) {
        runtime->scheduler_started = false;
        companion_u5_task_model_record_fault(&runtime->model);
    }
}

void companion_u5_freertos_runtime_record_recoverable_fault(
    companion_u5_freertos_runtime_t *runtime) {
    if (runtime == NULL)
        return;
    if (runtime->recoverable_step_faults != UINT32_MAX)
        ++runtime->recoverable_step_faults;
}

bool companion_u5_freertos_runtime_get_observability(
    const companion_u5_freertos_runtime_t *runtime,
    companion_u5_freertos_observability_t *observability) {
    if (runtime == NULL || observability == NULL) {
        return false;
    }

    *observability = (companion_u5_freertos_observability_t){0};
#if defined(COMPANION_U5_FREERTOS_KERNEL_AVAILABLE) && COMPANION_U5_FREERTOS_KERNEL_AVAILABLE
    /* Telemetry is advisory: aligned 32-bit reads on this Cortex-M target
     * may observe adjacent counters from different task iterations, but must
     * never mask interrupts before vTaskStartScheduler(). */
    observability->runtime_stack_min_free_words = g_runtime_stack_min_free_words;
    observability->ui_stack_min_free_words = g_ui_stack_min_free_words;
    observability->persistence_stack_min_free_words = g_persistence_stack_min_free_words;
    observability->runtime_deadline_misses = g_runtime_deadline_misses;
    observability->ui_deadline_misses = g_ui_deadline_misses;
    observability->ui_deadline_trace = g_ui_deadline_trace;
    observability->runtime_work_ticks_last = g_runtime_work_ticks_last;
    observability->runtime_work_ticks_max = g_runtime_work_ticks_max;
    observability->ui_work_ticks_last = g_ui_work_ticks_last;
    observability->ui_work_ticks_max = g_ui_work_ticks_max;
    observability->runtime_release_lateness_ticks_last = g_runtime_release_lateness_ticks_last;
    observability->runtime_release_lateness_ticks_max = g_runtime_release_lateness_ticks_max;
    observability->ui_release_lateness_ticks_last = g_ui_release_lateness_ticks_last;
    observability->ui_release_lateness_ticks_max = g_ui_release_lateness_ticks_max;
    observability->runtime_work_overrun_ticks_last = g_runtime_work_overrun_ticks_last;
    observability->runtime_work_overrun_ticks_max = g_runtime_work_overrun_ticks_max;
    observability->ui_work_overrun_ticks_last = g_ui_work_overrun_ticks_last;
    observability->ui_work_overrun_ticks_max = g_ui_work_overrun_ticks_max;
    observability->lvgl_handler_ticks_last = g_lvgl_handler_ticks_last;
    observability->lvgl_handler_ticks_max = g_lvgl_handler_ticks_max;
    observability->watchdog_starvations = companion_u5_task_watchdog_starvations(&g_task_watchdog);
#endif
    return true;
}
