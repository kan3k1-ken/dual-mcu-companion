#ifndef COMPANION_U5_LVGL_BINDING_H
#define COMPANION_U5_LVGL_BINDING_H

#include "lvgl_ui.h"

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define COMPANION_LVGL_TASK_QUEUE_LENGTH 1U
#define COMPANION_LVGL_TASK_STACK_BYTES 2048U
#define COMPANION_LVGL_TASK_PRIORITY 3U
#define COMPANION_LVGL_UPDATE_TIMEOUT_MS 0U
#define COMPANION_LVGL_AUTHORIZATION_LIFETIME_MS 30000U
#define COMPANION_LVGL_CONFIRMATION_DEBOUNCE_MS 30U

typedef bool (*companion_u5_lvgl_touch_adapter_fn)(void *context,
                                                   companion_u5_lvgl_touch_event_t *event);

typedef struct {
    companion_u5_lvgl_ui_t ui;
    bool started;
    companion_u5_lvgl_touch_adapter_fn touch_adapter;
    void *touch_context;
    bool administrator_authorized;
    uint32_t authorization_granted_at_ms;
    uint32_t last_tick_ms;
    bool authorization_clock_valid;
    bool authorization_rearm_required;
    bool confirmation_sampled;
    bool confirmation_pressed;
    bool confirmation_armed;
    uint32_t confirmation_changed_at_ms;
    companion_u5_lvgl_touch_event_t pending_touch_event;
    bool touch_pending;
} companion_u5_lvgl_binding_t;

typedef companion_u5_lvgl_request_result_t (*companion_u5_lvgl_request_handler_fn)(
    void *context, companion_u5_lvgl_request_t request);

/* Application-task/host-test contract: the caller owns the binding and all
 * snapshots during synchronous calls and zero-initializes the binding before
 * its first startup call. The target default is a cooperative,
 * nonblocking semantic stub. One frame and one touch slot are owned by the
 * binding; queue overflow drops the newest touch and reports false. Startup
 * and shutdown are idempotent, update/tick/touch use zero wait, no call
 * allocates, and adapters must not be installed or invoked from an ISR.
 * Administrator authorization lasts 30 seconds, is not refreshed by repeated
 * true samples, and every timestamped sample evaluates expiry against the
 * original grant. A false sample is required before re-arming after expiry.
 * Physical panel/touch publication remains unavailable until the reviewed
 * target transport callbacks are bound; semantic LVGL ownership is still
 * exercised by the target port when the exact LVGL package is enabled. */
bool companion_u5_lvgl_binding_startup(companion_u5_lvgl_binding_t *binding);
void companion_u5_lvgl_binding_shutdown(companion_u5_lvgl_binding_t *binding);
bool companion_u5_lvgl_binding_update(companion_u5_lvgl_binding_t *binding,
                                      const companion_u5_ui_normal_state_t *normal,
                                      const companion_u5_device_status_result_t *device);
bool companion_u5_lvgl_binding_update_status(companion_u5_lvgl_binding_t *binding,
                                             const companion_u5_lvgl_status_snapshot_t *status);
bool companion_u5_lvgl_binding_tick(companion_u5_lvgl_binding_t *binding, uint32_t now_ms);
bool companion_u5_lvgl_binding_touch(companion_u5_lvgl_binding_t *binding,
                                     companion_u5_lvgl_touch_event_t event);
companion_u5_lvgl_request_t
companion_u5_lvgl_binding_take_request(companion_u5_lvgl_binding_t *binding);
bool companion_u5_lvgl_binding_service_request(companion_u5_lvgl_binding_t *binding,
                                               companion_u5_lvgl_request_handler_fn handler,
                                               void *context);
void companion_u5_lvgl_binding_set_authorization(companion_u5_lvgl_binding_t *binding,
                                                 bool administrator_authorized, uint32_t now_ms);
/* UI-task polling of the board button. Returns whether the visible UI changed.
 * A stable release after account login must precede a stable press. */
bool companion_u5_lvgl_binding_sample_confirmation(companion_u5_lvgl_binding_t *binding,
                                                   bool pressed, uint32_t now_ms);
void companion_u5_lvgl_binding_set_touch_adapter(companion_u5_lvgl_binding_t *binding,
                                                 companion_u5_lvgl_touch_adapter_fn adapter,
                                                 void *context);

#ifdef __cplusplus
}
#endif

#endif
