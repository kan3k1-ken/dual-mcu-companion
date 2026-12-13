#ifndef COMPANION_U5_TASK_MODEL_H
#define COMPANION_U5_TASK_MODEL_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define COMPANION_U5_RUNTIME_PERIOD_MS 20U
#define COMPANION_U5_UI_PERIOD_MS 10U
#define COMPANION_U5_PERSISTENCE_PERIOD_MS 100U
#define COMPANION_U5_PERSISTENCE_TASK_PRIORITY 1U
#define COMPANION_U5_RUNTIME_TASK_PRIORITY 2U
#define COMPANION_U5_UI_TASK_PRIORITY 3U
/* The runtime task may publish a fault and persist the profile journal from
 * one bounded acquisition cycle.  The target .su report measures a 4208-byte
 * journal frame in that call chain; reserve 8 KiB so the first runtime cycle
 * cannot trip Cortex-M stack-limit hardware before the UI task runs. */
#define COMPANION_U5_RUNTIME_STACK_WORDS 2048U
/* LVGL rendering, touch dispatch, and the display flush completion path all
 * execute on the UI
 * task stack.  Matching-image high-water evidence left only
 * 1088 bytes free in 8 KiB, so reserve
 * 10 KiB and enforce 2 KiB headroom. */
#define COMPANION_U5_UI_STACK_WORDS 2560U
#define COMPANION_U5_PERSISTENCE_STACK_WORDS 2048U

_Static_assert(COMPANION_U5_UI_STACK_WORDS >= 2560U,
               "UI task stack must cover the LVGL target call chain");

typedef enum {
    COMPANION_U5_TASK_RUNTIME = 0,
    COMPANION_U5_TASK_UI,
    COMPANION_U5_TASK_PERSISTENCE,
    COMPANION_U5_TASK_COUNT
} companion_u5_task_id_t;

typedef enum {
    COMPANION_U5_TASK_STATE_STOPPED = 0,
    COMPANION_U5_TASK_STATE_RUNNING,
    COMPANION_U5_TASK_STATE_FAULTED,
    COMPANION_U5_TASK_STATE_SHUTDOWN
} companion_u5_task_state_t;

typedef enum {
    COMPANION_U5_TOUCH_NONE = 0,
    COMPANION_U5_TOUCH_PRESSED,
    COMPANION_U5_TOUCH_RELEASED
} companion_u5_task_touch_t;

typedef struct {
    companion_u5_task_id_t id;
    uint16_t priority;
    uint16_t stack_words;
    uint16_t cadence_ms;
    bool static_storage;
} companion_u5_task_descriptor_t;

typedef struct {
    uint32_t sequence;
    uint32_t timestamp_ms;
    const void *payload;
} companion_u5_task_snapshot_t;

typedef struct {
    companion_u5_task_descriptor_t tasks[COMPANION_U5_TASK_COUNT];
    uint8_t task_count;
    companion_u5_task_id_t lvgl_owner;
    companion_u5_task_state_t state;
    companion_u5_task_snapshot_t latest_snapshot;
    bool snapshot_pending;
    companion_u5_task_touch_t pending_touch;
    bool touch_pending;
    uint32_t dynamic_creation_count;
} companion_u5_task_model_t;

bool companion_u5_task_model_init(companion_u5_task_model_t *model);
bool companion_u5_task_model_publish_snapshot(companion_u5_task_model_t *model,
                                              const companion_u5_task_snapshot_t *snapshot);
bool companion_u5_task_model_take_snapshot(companion_u5_task_model_t *model,
                                           companion_u5_task_snapshot_t *snapshot);
bool companion_u5_task_model_admit_touch(companion_u5_task_model_t *model,
                                         companion_u5_task_touch_t touch);
companion_u5_task_touch_t companion_u5_task_model_take_touch(companion_u5_task_model_t *model);
void companion_u5_task_model_record_fault(companion_u5_task_model_t *model);
void companion_u5_task_model_shutdown(companion_u5_task_model_t *model);
bool companion_u5_task_model_set_state(companion_u5_task_model_t *model,
                                       companion_u5_task_state_t state);

#ifdef __cplusplus
}
#endif

#endif
