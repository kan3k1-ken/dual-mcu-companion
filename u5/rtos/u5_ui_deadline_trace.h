#ifndef COMPANION_U5_UI_DEADLINE_TRACE_H
#define COMPANION_U5_UI_DEADLINE_TRACE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Diagnostic only; never changes the deadline counter or wake anchor. */
typedef struct {
    uint32_t start_tick;
    uint32_t step_ticks;
    uint32_t handler_ticks;
    uint32_t dma_wait_ms;
    uint32_t release_lateness_ticks;
    uint32_t work_ticks;
    uint32_t completed_tick;
} companion_u5_ui_deadline_trace_t;

static inline bool companion_u5_ui_deadline_trace_record(
    volatile companion_u5_ui_deadline_trace_t *trace, uint32_t release_tick, uint32_t start_tick,
    uint32_t handler_start_tick, uint32_t handler_completed_tick, uint32_t completed_tick,
    uint32_t period_ticks, uint32_t dma_wait_ms) {
    if (trace == NULL || period_ticks == 0U ||
        (int32_t)(completed_tick - (release_tick + period_ticks)) <= 0) {
        return false;
    }
    const int32_t lateness = (int32_t)(start_tick - release_tick);
    *trace = (companion_u5_ui_deadline_trace_t){
        .start_tick = start_tick,
        .step_ticks = handler_start_tick - start_tick,
        .handler_ticks = handler_completed_tick - handler_start_tick,
        .dma_wait_ms = dma_wait_ms,
        .release_lateness_ticks = lateness > 0 ? (uint32_t)lateness : 0U,
        .work_ticks = completed_tick - start_tick,
        .completed_tick = completed_tick,
    };
    return true;
}

#endif
