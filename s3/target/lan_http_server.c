#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdatomic.h>
#include <string.h>

#include "target_runtime.h"
#include "pwa_assets.h"
#include "espclaw_wechat_http_request.h"

size_t companion_s3_lan_http_task_stack_size(void) { return 8192U; }

typedef struct {
    uint32_t taken_request_id;
    uint32_t taken_admission_generation;
    bool taken_reservation_required;
    bool malformed_request_pending;
    bool malformed_reservation_required;
    uint32_t malformed_reservation_request_id;
    uint32_t recovery_request_id;
    bool recovery_reservation_required;
    uint32_t retired_request_id;
    uint32_t retired_admission_generation;
    bool retired_request_pending;
} lan_http_ownership_state_t;

static void ownership_clear_taken(lan_http_ownership_state_t *ownership) {
    if (ownership == NULL) {
        return;
    }
    ownership->taken_request_id = 0U;
    ownership->taken_admission_generation = 0U;
    ownership->taken_reservation_required = false;
}

static void ownership_record_taken(lan_http_ownership_state_t *ownership, uint32_t request_id,
                                   uint32_t admission_generation, bool reservation_required) {
    if (ownership == NULL) {
        return;
    }
    ownership->taken_request_id = request_id;
    ownership->taken_admission_generation = admission_generation;
    ownership->taken_reservation_required = reservation_required;
}

static void ownership_clear_malformed(lan_http_ownership_state_t *ownership) {
    if (ownership == NULL) {
        return;
    }
    ownership->malformed_request_pending = false;
    ownership->malformed_reservation_required = false;
    ownership->malformed_reservation_request_id = 0U;
}

static void ownership_record_malformed(lan_http_ownership_state_t *ownership, uint32_t request_id,
                                       bool reservation_required, uint32_t active_request_id) {
    if (ownership == NULL) {
        return;
    }
    ownership->malformed_request_pending = true;
    ownership->malformed_reservation_required = reservation_required;
    /* A zero-ID item cannot be completed by the caller. The active scheduler
     * reservation is the only recoverable ownership token for that item. */
    ownership->malformed_reservation_request_id = request_id != 0U ? request_id : active_request_id;
}

static void ownership_clear_recovery(lan_http_ownership_state_t *ownership) {
    if (ownership == NULL) {
        return;
    }
    ownership->recovery_request_id = 0U;
    ownership->recovery_reservation_required = false;
}

static void ownership_record_recovery(lan_http_ownership_state_t *ownership, uint32_t request_id,
                                      bool reservation_required) {
    if (ownership == NULL || request_id == 0U) {
        return;
    }
    ownership->recovery_request_id = request_id;
    ownership->recovery_reservation_required = reservation_required;
}

static void ownership_record_retired(lan_http_ownership_state_t *ownership) {
    if (ownership == NULL || ownership->taken_request_id == 0U) {
        return;
    }
    ownership->retired_request_id = ownership->taken_request_id;
    ownership->retired_admission_generation = ownership->taken_admission_generation;
    ownership->retired_request_pending = true;
}

#if defined(COMPANION_S3_LAN_HTTP_HOST_TEST)

typedef enum {
    HOST_SEMAPHORE_AVAILABLE = 0,
    HOST_SEMAPHORE_HELD,
    HOST_SEMAPHORE_HANDOFF_FAILED,
} host_semaphore_state_t;

typedef struct {
    lan_http_ownership_state_t ownership;
    bool queue_present;
    uint32_t queued_request_id;
    uint32_t queued_admission_generation;
    bool queued_reservation_required;
    uint32_t active_request_id;
    uint32_t last_admitted_request_id;
    bool release_allowed;
    bool runtime_lock_available;
    host_semaphore_state_t recovery_semaphore_state;
    host_semaphore_state_t lifecycle_gate_state;
    bool deferred_quarantine_publication;
    bool handoff_failure_pending;
    bool terminal_handoff_failure;
    uint32_t normal_stop_wait_count;
    uint32_t release_count;
    bool stopping;
    bool quarantined;
    bool quarantine_drained;
    bool server_stopped;
    bool server_started;
} companion_s3_lan_http_host_model_t;

static companion_s3_lan_http_host_model_t *host_model(void *storage) {
    return (companion_s3_lan_http_host_model_t *)storage;
}

static void host_mark_terminal_handoff_failure(companion_s3_lan_http_host_model_t *model) {
    if (model == NULL) {
        return;
    }
    model->terminal_handoff_failure = true;
    model->stopping = true;
    model->quarantined = true;
}

static bool host_take_semaphore(host_semaphore_state_t *state) {
    if (state == NULL || *state != HOST_SEMAPHORE_AVAILABLE) {
        return false;
    }
    *state = HOST_SEMAPHORE_HELD;
    return true;
}

static bool host_give_semaphore(companion_s3_lan_http_host_model_t *model,
                                host_semaphore_state_t *state, bool handoff_succeeds) {
    if (model == NULL || state == NULL || *state != HOST_SEMAPHORE_HELD) {
        return false;
    }
    if (handoff_succeeds) {
        *state = HOST_SEMAPHORE_AVAILABLE;
        return true;
    }
    *state = HOST_SEMAPHORE_HANDOFF_FAILED;
    host_mark_terminal_handoff_failure(model);
    return false;
}

static bool host_release(companion_s3_lan_http_host_model_t *model, uint32_t request_id) {
    if (model == NULL || request_id == 0U) {
        return false;
    }
    if (model->active_request_id == 0U) {
        return true;
    }
    if (model->active_request_id != request_id || !model->release_allowed) {
        return false;
    }
    model->active_request_id = 0U;
    model->release_count++;
    return true;
}

static bool host_acknowledge_malformed(companion_s3_lan_http_host_model_t *model) {
    uint32_t request_id;

    if (model == NULL || !model->ownership.malformed_request_pending) {
        return model != NULL;
    }
    if (!model->ownership.malformed_reservation_required) {
        ownership_clear_malformed(&model->ownership);
        return true;
    }
    request_id = model->ownership.malformed_reservation_request_id;
    if (request_id == 0U || model->active_request_id == 0U) {
        ownership_clear_malformed(&model->ownership);
        return true;
    }
    if (!host_release(model, request_id)) {
        return false;
    }
    ownership_clear_malformed(&model->ownership);
    return true;
}

static bool host_acknowledge_recovery(companion_s3_lan_http_host_model_t *model) {
    uint32_t request_id;

    if (model == NULL || model->ownership.recovery_request_id == 0U) {
        return model != NULL;
    }
    if (!model->ownership.recovery_reservation_required) {
        ownership_clear_recovery(&model->ownership);
        return true;
    }
    request_id = model->ownership.recovery_request_id;
    if (model->active_request_id == 0U) {
        ownership_clear_recovery(&model->ownership);
        return true;
    }
    if (!host_release(model, request_id)) {
        return false;
    }
    ownership_clear_recovery(&model->ownership);
    return true;
}

static bool host_acknowledge_taken(companion_s3_lan_http_host_model_t *model) {
    uint32_t request_id;

    if (model == NULL || model->ownership.taken_request_id == 0U) {
        return model != NULL;
    }
    if (!model->ownership.taken_reservation_required || model->active_request_id == 0U) {
        model->ownership.taken_reservation_required = false;
        return true;
    }
    request_id = model->ownership.taken_request_id;
    if (!host_release(model, request_id)) {
        return false;
    }
    model->ownership.taken_reservation_required = false;
    return true;
}

static bool host_discard_queue(companion_s3_lan_http_host_model_t *model) {
    if (model == NULL) {
        return false;
    }
    if (!model->queue_present) {
        return true;
    }
    if (model->queued_request_id == 0U) {
        ownership_record_malformed(&model->ownership, 0U, model->queued_reservation_required,
                                   model->active_request_id);
        model->queue_present = false;
        return host_acknowledge_malformed(model);
    }
    if (model->queued_reservation_required && model->active_request_id != 0U &&
        model->active_request_id != model->queued_request_id) {
        return false;
    }
    if (model->queued_reservation_required && !host_release(model, model->queued_request_id)) {
        return false;
    }
    model->queue_present = false;
    return true;
}

/* Every normal take path must finish by handing its serialized ownership back.
 * A failed handoff quarantines the adapter even when no item was dequeued or
 * the caller supplied an undersized frame buffer. The deferred host window
 * models the state gate remaining held until quarantine publication completes. */
static int host_finish_take(companion_s3_lan_http_host_model_t *model, int result,
                            bool runtime_handoff_succeeds, bool recovery_handoff_succeeds,
                            bool state_handoff_succeeds) {
    bool recovery_handoff_complete;

    if (model == NULL) {
        return 2;
    }
    recovery_handoff_complete =
        host_give_semaphore(model, &model->recovery_semaphore_state, recovery_handoff_succeeds);
    if (!runtime_handoff_succeeds || !recovery_handoff_complete) {
        if (model->deferred_quarantine_publication && recovery_handoff_complete) {
            model->handoff_failure_pending = true;
        } else {
            model->stopping = true;
            model->quarantined = true;
            (void)host_give_semaphore(model, &model->lifecycle_gate_state, state_handoff_succeeds);
        }
        return 2;
    }
    if (!host_give_semaphore(model, &model->lifecycle_gate_state, state_handoff_succeeds)) {
        return 2;
    }
    return result;
}

size_t companion_s3_lan_http_host_model_size(void) {
    return sizeof(companion_s3_lan_http_host_model_t);
}

void companion_s3_lan_http_host_model_init(void *storage) {
    companion_s3_lan_http_host_model_t *model = host_model(storage);

    if (model != NULL) {
        (void)memset(model, 0, sizeof(*model));
        ownership_clear_recovery(&model->ownership);
        model->release_allowed = true;
        model->runtime_lock_available = true;
        model->recovery_semaphore_state = HOST_SEMAPHORE_AVAILABLE;
        model->lifecycle_gate_state = HOST_SEMAPHORE_AVAILABLE;
    }
}

bool companion_s3_lan_http_host_model_start_with_handoff(void *storage,
                                                         bool recovery_handoff_succeeds) {
    companion_s3_lan_http_host_model_t *model = host_model(storage);

    if (model == NULL || model->terminal_handoff_failure || model->server_started ||
        model->ownership.retired_request_pending || model->ownership.malformed_request_pending ||
        model->ownership.recovery_request_id != 0U || model->ownership.taken_request_id != 0U ||
        model->ownership.taken_reservation_required ||
        !host_take_semaphore(&model->recovery_semaphore_state)) {
        return false;
    }
    model->server_started = true;
    model->server_stopped = false;
    model->stopping = false;
    model->quarantined = false;
    model->quarantine_drained = false;
    return host_give_semaphore(model, &model->recovery_semaphore_state, recovery_handoff_succeeds);
}

bool companion_s3_lan_http_host_model_start(void *storage) {
    return companion_s3_lan_http_host_model_start_with_handoff(storage, true);
}

bool companion_s3_lan_http_host_model_enqueue(void *storage, uint32_t request_id,
                                              uint32_t admission_generation,
                                              bool reservation_required) {
    companion_s3_lan_http_host_model_t *model = host_model(storage);

    if (model == NULL || model->terminal_handoff_failure || model->queue_present ||
        (request_id != 0U && request_id <= model->last_admitted_request_id)) {
        return false;
    }
    model->queue_present = true;
    model->queued_request_id = request_id;
    model->queued_admission_generation = admission_generation;
    model->queued_reservation_required = reservation_required;
    if (request_id != 0U) {
        model->last_admitted_request_id = request_id;
    }
    return true;
}

void companion_s3_lan_http_host_model_set_active(void *storage, uint32_t request_id) {
    companion_s3_lan_http_host_model_t *model = host_model(storage);

    if (model != NULL) {
        model->active_request_id = request_id;
    }
}

void companion_s3_lan_http_host_model_set_release_allowed(void *storage, bool allowed) {
    companion_s3_lan_http_host_model_t *model = host_model(storage);

    if (model != NULL) {
        model->release_allowed = allowed;
    }
}

void companion_s3_lan_http_host_model_set_recovery_lock_available(void *storage, bool available) {
    companion_s3_lan_http_host_model_t *model = host_model(storage);

    if (model != NULL) {
        model->recovery_semaphore_state =
            available ? HOST_SEMAPHORE_AVAILABLE : HOST_SEMAPHORE_HELD;
    }
}

void companion_s3_lan_http_host_model_set_state_lock_available(void *storage, bool available) {
    companion_s3_lan_http_host_model_t *model = host_model(storage);

    if (model != NULL) {
        model->lifecycle_gate_state = available ? HOST_SEMAPHORE_AVAILABLE : HOST_SEMAPHORE_HELD;
    }
}

void companion_s3_lan_http_host_model_set_runtime_lock_available(void *storage, bool available) {
    companion_s3_lan_http_host_model_t *model = host_model(storage);

    if (model != NULL) {
        model->runtime_lock_available = available;
    }
}

void companion_s3_lan_http_host_model_set_deferred_quarantine(void *storage, bool deferred) {
    companion_s3_lan_http_host_model_t *model = host_model(storage);

    if (model != NULL) {
        model->deferred_quarantine_publication = deferred;
    }
}

bool companion_s3_lan_http_host_model_publish_deferred_quarantine(void *storage) {
    companion_s3_lan_http_host_model_t *model = host_model(storage);

    if (model == NULL || model->terminal_handoff_failure || !model->handoff_failure_pending ||
        model->lifecycle_gate_state != HOST_SEMAPHORE_HELD) {
        return false;
    }
    model->stopping = true;
    model->quarantined = true;
    model->handoff_failure_pending = false;
    model->deferred_quarantine_publication = false;
    return host_give_semaphore(model, &model->lifecycle_gate_state, true);
}

int companion_s3_lan_http_host_model_take_with_handoffs(void *storage, uint32_t current_generation,
                                                        size_t expected_frame_length,
                                                        size_t frame_length, size_t frame_capacity,
                                                        bool runtime_handoff_succeeds,
                                                        bool recovery_handoff_succeeds,
                                                        uint32_t *request_id);
int companion_s3_lan_http_host_model_take_with_all_handoffs(
    void *storage, uint32_t current_generation, size_t expected_frame_length, size_t frame_length,
    size_t frame_capacity, bool runtime_handoff_succeeds, bool recovery_handoff_succeeds,
    bool state_handoff_succeeds, uint32_t *request_id);

int companion_s3_lan_http_host_model_take(void *storage, uint32_t current_generation,
                                          size_t expected_frame_length, size_t frame_length,
                                          size_t frame_capacity, bool handoff_succeeds,
                                          uint32_t *request_id) {
    return companion_s3_lan_http_host_model_take_with_handoffs(
        storage, current_generation, expected_frame_length, frame_length, frame_capacity,
        handoff_succeeds, true, request_id);
}

int companion_s3_lan_http_host_model_take_with_handoffs(void *storage, uint32_t current_generation,
                                                        size_t expected_frame_length,
                                                        size_t frame_length, size_t frame_capacity,
                                                        bool runtime_handoff_succeeds,
                                                        bool recovery_handoff_succeeds,
                                                        uint32_t *request_id) {
    return companion_s3_lan_http_host_model_take_with_all_handoffs(
        storage, current_generation, expected_frame_length, frame_length, frame_capacity,
        runtime_handoff_succeeds, recovery_handoff_succeeds, true, request_id);
}

int companion_s3_lan_http_host_model_take_with_all_handoffs(
    void *storage, uint32_t current_generation, size_t expected_frame_length, size_t frame_length,
    size_t frame_capacity, bool runtime_handoff_succeeds, bool recovery_handoff_succeeds,
    bool state_handoff_succeeds, uint32_t *request_id) {
    companion_s3_lan_http_host_model_t *model = host_model(storage);
    uint32_t taken_request_id;
    bool admission_current;

    if (model == NULL || request_id == NULL || model->terminal_handoff_failure) {
        return 2;
    }
    *request_id = 0U;
    if (model->quarantined) {
        if (!host_take_semaphore(&model->recovery_semaphore_state)) {
            return 2;
        }
        if (model->quarantine_drained) {
            return host_give_semaphore(model, &model->recovery_semaphore_state,
                                       recovery_handoff_succeeds)
                       ? 0
                       : 2;
        }
        *request_id = model->ownership.taken_request_id;
        (void)host_give_semaphore(model, &model->recovery_semaphore_state,
                                  recovery_handoff_succeeds);
        return 2;
    }
    if (!host_take_semaphore(&model->lifecycle_gate_state)) {
        return 3;
    }
    if (!model->runtime_lock_available) {
        return host_give_semaphore(model, &model->lifecycle_gate_state, state_handoff_succeeds) ? 3
                                                                                                : 2;
    }
    if (!host_take_semaphore(&model->recovery_semaphore_state)) {
        if (!runtime_handoff_succeeds) {
            model->stopping = true;
            model->quarantined = true;
        }
        return host_give_semaphore(model, &model->lifecycle_gate_state, state_handoff_succeeds) &&
                       runtime_handoff_succeeds
                   ? 3
                   : 2;
    }
    if (model->ownership.malformed_request_pending) {
        return host_finish_take(model, 2, runtime_handoff_succeeds, recovery_handoff_succeeds,
                                state_handoff_succeeds);
    }
    if (model->ownership.taken_request_id != 0U) {
        *request_id = model->ownership.taken_request_id;
        return host_finish_take(model, 2, runtime_handoff_succeeds, recovery_handoff_succeeds,
                                state_handoff_succeeds);
    }
    if (!model->queue_present) {
        return host_finish_take(model, 0, runtime_handoff_succeeds, recovery_handoff_succeeds,
                                state_handoff_succeeds);
    }
    if (model->queued_request_id == 0U) {
        ownership_record_malformed(&model->ownership, 0U, model->queued_reservation_required,
                                   model->active_request_id);
        model->queue_present = false;
        if (!host_acknowledge_malformed(model)) {
            model->stopping = true;
            model->quarantined = true;
        }
        return host_finish_take(model, 2, runtime_handoff_succeeds, recovery_handoff_succeeds,
                                state_handoff_succeeds);
    }
    if (frame_length != expected_frame_length) {
        taken_request_id = model->queued_request_id;
        ownership_record_taken(&model->ownership, taken_request_id,
                               model->queued_admission_generation,
                               model->queued_reservation_required);
        model->queue_present = false;
        *request_id = taken_request_id;
        if (!runtime_handoff_succeeds || !recovery_handoff_succeeds) {
            ownership_record_recovery(&model->ownership, taken_request_id,
                                      model->queued_reservation_required);
        }
        return host_finish_take(model, 2, runtime_handoff_succeeds, recovery_handoff_succeeds,
                                state_handoff_succeeds);
    }
    if (frame_capacity < frame_length) {
        return host_finish_take(model, 2, runtime_handoff_succeeds, recovery_handoff_succeeds,
                                state_handoff_succeeds);
    }
    taken_request_id = model->queued_request_id;
    admission_current = model->queued_admission_generation == current_generation;
    ownership_record_taken(&model->ownership, taken_request_id, model->queued_admission_generation,
                           model->queued_reservation_required);
    model->queue_present = false;
    *request_id = taken_request_id;
    if (!runtime_handoff_succeeds || !recovery_handoff_succeeds) {
        ownership_record_recovery(&model->ownership, taken_request_id,
                                  model->queued_reservation_required);
    }
    return host_finish_take(model, admission_current ? 1 : 2, runtime_handoff_succeeds,
                            recovery_handoff_succeeds, state_handoff_succeeds);
}

bool companion_s3_lan_http_host_model_begin_stop(void *storage) {
    companion_s3_lan_http_host_model_t *model = host_model(storage);

    if (model == NULL || model->terminal_handoff_failure) {
        return false;
    }
    if (!model->quarantined) {
        if (!host_take_semaphore(&model->lifecycle_gate_state)) {
            return false;
        }
        model->normal_stop_wait_count++;
        model->stopping = true;
        return host_give_semaphore(model, &model->lifecycle_gate_state, true);
    }
    if (!host_take_semaphore(&model->recovery_semaphore_state)) {
        return false;
    }
    if (!host_discard_queue(model) || !host_acknowledge_taken(model) ||
        !host_acknowledge_malformed(model) || !host_acknowledge_recovery(model)) {
        (void)host_give_semaphore(model, &model->recovery_semaphore_state, true);
        return false;
    }
    model->quarantine_drained = true;
    return host_give_semaphore(model, &model->recovery_semaphore_state, true);
}

bool companion_s3_lan_http_host_model_cancel_queued_with_handoff(void *storage,
                                                                 bool handoff_succeeds) {
    companion_s3_lan_http_host_model_t *model = host_model(storage);
    bool discarded;

    if (model == NULL || model->terminal_handoff_failure ||
        !host_take_semaphore(&model->recovery_semaphore_state)) {
        return false;
    }
    discarded = host_discard_queue(model);
    return host_give_semaphore(model, &model->recovery_semaphore_state, handoff_succeeds) &&
           discarded;
}

bool companion_s3_lan_http_host_model_complete_with_handoffs(void *storage, uint32_t request_id,
                                                             bool runtime_handoff_succeeds,
                                                             bool recovery_handoff_succeeds);
bool companion_s3_lan_http_host_model_complete_with_all_handoffs(void *storage, uint32_t request_id,
                                                                 bool runtime_handoff_succeeds,
                                                                 bool recovery_handoff_succeeds,
                                                                 bool state_handoff_succeeds);

bool companion_s3_lan_http_host_model_complete_with_handoff(void *storage, uint32_t request_id,
                                                            bool handoff_succeeds) {
    return companion_s3_lan_http_host_model_complete_with_handoffs(storage, request_id, true,
                                                                   handoff_succeeds);
}

bool companion_s3_lan_http_host_model_complete_with_handoffs(void *storage, uint32_t request_id,
                                                             bool runtime_handoff_succeeds,
                                                             bool recovery_handoff_succeeds) {
    return companion_s3_lan_http_host_model_complete_with_all_handoffs(
        storage, request_id, runtime_handoff_succeeds, recovery_handoff_succeeds, true);
}

bool companion_s3_lan_http_host_model_complete_with_all_handoffs(void *storage, uint32_t request_id,
                                                                 bool runtime_handoff_succeeds,
                                                                 bool recovery_handoff_succeeds,
                                                                 bool state_handoff_succeeds) {
    companion_s3_lan_http_host_model_t *model = host_model(storage);
    bool lifecycle_gate_held;

    if (model == NULL || request_id == 0U || model->terminal_handoff_failure) {
        return false;
    }
    lifecycle_gate_held = !model->quarantined && !model->ownership.retired_request_pending;
    if (lifecycle_gate_held && !host_take_semaphore(&model->lifecycle_gate_state)) {
        return false;
    }
    if (!host_take_semaphore(&model->recovery_semaphore_state)) {
        if (lifecycle_gate_held) {
            (void)host_give_semaphore(model, &model->lifecycle_gate_state, true);
        }
        return false;
    }
    if (model->ownership.retired_request_pending &&
        request_id == model->ownership.retired_request_id) {
        if (!runtime_handoff_succeeds) {
            model->stopping = true;
            model->quarantined = true;
        }
        if (!runtime_handoff_succeeds ||
            !host_give_semaphore(model, &model->recovery_semaphore_state,
                                 recovery_handoff_succeeds)) {
            if (lifecycle_gate_held) {
                (void)host_give_semaphore(model, &model->lifecycle_gate_state,
                                          state_handoff_succeeds);
            }
            return false;
        }
        model->ownership.retired_request_id = 0U;
        model->ownership.retired_admission_generation = 0U;
        model->ownership.retired_request_pending = false;
        return true;
    }
    if (model->ownership.taken_request_id != request_id) {
        (void)host_give_semaphore(model, &model->recovery_semaphore_state, true);
        if (lifecycle_gate_held) {
            (void)host_give_semaphore(model, &model->lifecycle_gate_state, true);
        }
        return false;
    }
    if (!runtime_handoff_succeeds || !recovery_handoff_succeeds) {
        /* A runtime-mutex failure can drain through recovery_mutex. A failed
         * recovery give is terminal; the retained token then documents the
         * unreconciled ownership instead of authorizing a retry. */
        if (!host_acknowledge_taken(model)) {
            return false;
        }
        model->stopping = true;
        model->quarantined = true;
        (void)host_give_semaphore(model, &model->recovery_semaphore_state,
                                  recovery_handoff_succeeds);
        if (lifecycle_gate_held) {
            (void)host_give_semaphore(model, &model->lifecycle_gate_state, state_handoff_succeeds);
        }
        return false;
    }
    if (!host_acknowledge_taken(model)) {
        (void)host_give_semaphore(model, &model->recovery_semaphore_state, true);
        if (lifecycle_gate_held) {
            (void)host_give_semaphore(model, &model->lifecycle_gate_state, true);
        }
        return false;
    }
    ownership_clear_taken(&model->ownership);
    if (!host_give_semaphore(model, &model->recovery_semaphore_state, true)) {
        return false;
    }
    return !lifecycle_gate_held ||
           host_give_semaphore(model, &model->lifecycle_gate_state, state_handoff_succeeds);
}

bool companion_s3_lan_http_host_model_complete(void *storage, uint32_t request_id) {
    return companion_s3_lan_http_host_model_complete_with_handoff(storage, request_id, true);
}

bool companion_s3_lan_http_host_model_stop_with_handoff(void *storage,
                                                        bool recovery_handoff_succeeds);
bool companion_s3_lan_http_host_model_stop_with_handoffs(void *storage,
                                                         bool recovery_handoff_succeeds,
                                                         bool state_handoff_succeeds);

bool companion_s3_lan_http_host_model_stop(void *storage) {
    return companion_s3_lan_http_host_model_stop_with_handoffs(storage, true, true);
}

bool companion_s3_lan_http_host_model_stop_with_handoff(void *storage,
                                                        bool recovery_handoff_succeeds) {
    return companion_s3_lan_http_host_model_stop_with_handoffs(storage, recovery_handoff_succeeds,
                                                               true);
}

bool companion_s3_lan_http_host_model_stop_with_handoffs(void *storage,
                                                         bool recovery_handoff_succeeds,
                                                         bool state_handoff_succeeds) {
    companion_s3_lan_http_host_model_t *model = host_model(storage);
    bool state_gate_held = false;

    if (model == NULL || model->terminal_handoff_failure ||
        (!model->stopping && !companion_s3_lan_http_host_model_begin_stop(storage))) {
        return false;
    }
    if (!model->quarantined) {
        state_gate_held = host_take_semaphore(&model->lifecycle_gate_state);
        if (!state_gate_held) {
            return false;
        }
    }
    if (!host_take_semaphore(&model->recovery_semaphore_state)) {
        if (state_gate_held) {
            (void)host_give_semaphore(model, &model->lifecycle_gate_state, true);
        }
        return false;
    }
    if (!host_discard_queue(model) || !host_acknowledge_taken(model) ||
        !host_acknowledge_malformed(model) || !host_acknowledge_recovery(model)) {
        (void)host_give_semaphore(model, &model->recovery_semaphore_state, true);
        if (state_gate_held) {
            (void)host_give_semaphore(model, &model->lifecycle_gate_state, true);
        }
        return false;
    }
    if (model->ownership.taken_request_id != 0U) {
        ownership_record_retired(&model->ownership);
        ownership_clear_taken(&model->ownership);
    }
    if (state_gate_held &&
        !host_give_semaphore(model, &model->lifecycle_gate_state, state_handoff_succeeds)) {
        return false;
    }
    if (!host_give_semaphore(model, &model->recovery_semaphore_state, recovery_handoff_succeeds)) {
        return false;
    }
    model->server_stopped = true;
    model->server_started = false;
    return true;
}

bool companion_s3_lan_http_host_model_queue_empty(const void *storage) {
    const companion_s3_lan_http_host_model_t *model =
        (const companion_s3_lan_http_host_model_t *)storage;

    return model != NULL && !model->queue_present;
}

uint32_t companion_s3_lan_http_host_model_release_count(const void *storage) {
    const companion_s3_lan_http_host_model_t *model =
        (const companion_s3_lan_http_host_model_t *)storage;

    return model == NULL ? 0U : model->release_count;
}

uint32_t companion_s3_lan_http_host_model_normal_stop_wait_count(const void *storage) {
    const companion_s3_lan_http_host_model_t *model =
        (const companion_s3_lan_http_host_model_t *)storage;

    return model == NULL ? 0U : model->normal_stop_wait_count;
}

bool companion_s3_lan_http_host_model_retired_pending(const void *storage) {
    const companion_s3_lan_http_host_model_t *model =
        (const companion_s3_lan_http_host_model_t *)storage;

    return model != NULL && model->ownership.retired_request_pending;
}

uint32_t companion_s3_lan_http_host_model_retired_generation(const void *storage) {
    const companion_s3_lan_http_host_model_t *model =
        (const companion_s3_lan_http_host_model_t *)storage;

    return model == NULL ? 0U : model->ownership.retired_admission_generation;
}

#else

#include "lan_http_server.h"

#include "face_model_deployment.h"
#include "offline_tts_asset.h"
#include "alarm_target.h"
#include "cota_file.h"
#include "espclaw_skill_dispatcher.h"
#include "online_ai_admission.h"
#include "online_ai_http_request.h"
#include "online_ai_provisioning_owner.h"
#include "online_ai_target_service.h"
#include "espclaw_provider_provisioning_owner.h"
#include "espclaw_provider_provisioning_request.h"
#include "cJSON.h"
#include "session_bootstrap_request.h"
#include "wifi_provisioning_owner.h"
#include "wifi_provisioning_request.h"
#include "wifi_credentials.h"
#include "xiaozhi_http_request.h"
#include "xiaozhi_interaction_owner.h"
#include "pwa_state_api.h"
#include "lan_video_stream_session.h"
#include "lan_video_worker_lifecycle.h"
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_timer.h"
#include "mcp_mdns.h"
#include "mdns.h"
#include "mbedtls/sha256.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/idf_additions.h"
#include "lwip/sockets.h"

#include <limits.h>
#include <stdio.h>
#include <time.h>
#include "nvs.h"
#include "sdkconfig.h"

static const char *TAG = "companion_lan";

#define COMPANION_S3_LAN_HTTP_URI "/api/v1/intent"
#define COMPANION_S3_LAN_HTTP_INDEX_URI "/"
#define COMPANION_S3_LAN_HTTP_APP_URI "/app.js"
#define COMPANION_S3_LAN_HTTP_MANIFEST_URI "/manifest.webmanifest"
#define COMPANION_S3_LAN_HTTP_STATUS_URI "/api/v1/status"
#define COMPANION_S3_LAN_HTTP_MOOD_WEEK_URI "/api/v1/mood/week"
#define COMPANION_S3_LAN_HTTP_PRIVACY_URI "/api/v1/privacy"
#define COMPANION_S3_LAN_HTTP_ENVIRONMENT_URI "/api/v1/environment"
#define COMPANION_S3_LAN_HTTP_HOME_URI "/api/v1/home"
#define COMPANION_S3_LAN_HTTP_PHOTO_URI "/api/v1/photo"
#define COMPANION_S3_LAN_HTTP_VIDEO_URI "/api/v1/video"
#define COMPANION_S3_LAN_HTTP_CHAT_URI "/api/v1/chat"
#define COMPANION_S3_LAN_HTTP_SESSION_URI "/api/v1/session"
#define COMPANION_S3_LAN_HTTP_SESSION_PAIRING_URI "/api/v1/session/pairing"
#define COMPANION_S3_LAN_HTTP_XIAOZHI_CONFIG_URI "/api/v1/xiaozhi/config"
#define COMPANION_S3_LAN_HTTP_XIAOZHI_INTERACTION_URI "/api/v1/xiaozhi/interaction"
#define COMPANION_S3_LAN_HTTP_ONLINE_AI_CONFIG_URI "/api/v1/online-ai/config"
#define COMPANION_S3_LAN_HTTP_WIFI_CONFIG_URI "/api/v1/wifi/config"
#define COMPANION_S3_LAN_HTTP_ESPCLAW_QR_URI "/api/v1/espclaw/wechat/qr"
#define COMPANION_S3_LAN_HTTP_ESPCLAW_CONFIG_URI "/api/v1/espclaw/wechat/config"
#define COMPANION_S3_LAN_HTTP_ESPCLAW_PROVIDER_CONFIG_URI "/api/v1/espclaw/provider/config"
#define COMPANION_S3_LAN_HTTP_FACE_MODEL_DETECTOR_URI "/api/v1/face/model/detector"
#define COMPANION_S3_LAN_HTTP_FACE_MODEL_FEATURE_URI "/api/v1/face/model/feature"
#define COMPANION_S3_LAN_HTTP_FACE_MODEL_MSR_URI "/api/v1/face/model/landmark-msr"
#define COMPANION_S3_LAN_HTTP_FACE_MODEL_MNP_URI "/api/v1/face/model/landmark-mnp"
#define COMPANION_S3_LAN_HTTP_FACE_MODEL_CHUNK_BYTES (512U)
#define COMPANION_S3_LAN_HTTP_TTS_ASSET_URI "/api/v1/voice/tts/asset"
#define COMPANION_S3_LAN_HTTP_ALIGNED_FACE_URI "/api/v1/face/capture"
#define COMPANION_S3_LAN_HTTP_GUIDED_FACE_URI "/api/v1/face/preview"
#define COMPANION_S3_LAN_HTTP_ENROLL_FACE_URI "/api/v1/face/enroll-admin"
#define COMPANION_S3_LAN_HTTP_RECOGNIZE_FACE_URI "/api/v1/face/recognize"
#define COMPANION_S3_LAN_HTTP_ESPCLAW_QR_START_BODY_CAPACITY (256U)
#define COMPANION_S3_LAN_HTTP_ESPCLAW_QR_RESPONSE_CAPACITY (1536U)
#define COMPANION_S3_LAN_HTTP_SESSION_HEADER "X-Companion-Session-Id"
#define COMPANION_S3_LAN_HTTP_PAIRING_HEADER "X-Companion-Administrator-Pairing-Code"
#define COMPANION_S3_LAN_HTTP_INTENT_LIFETIME_MS (5000U)
#define COMPANION_S3_LAN_HTTP_START_STOP_ATTEMPTS (2U)

typedef struct {
    uint32_t request_id;
    size_t length;
    bool reservation_required;
    uint32_t admission_generation;
    uint8_t frame[COMPANION_UART_INTENT_FRAME_SIZE];
} pending_intent_t;

typedef struct {
    httpd_handle_t server;
    companion_s3_lan_http_runtime_t *runtime;
    QueueHandle_t queue;
    SemaphoreHandle_t runtime_mutex;
    atomic_bool stopping;
    atomic_bool quarantined;
    atomic_bool terminal_handoff_failure;
    atomic_bool server_stopped;
    atomic_bool quarantine_drained;
    SemaphoreHandle_t state_gate;
    StaticSemaphore_t state_gate_control;
    SemaphoreHandle_t recovery_mutex;
    StaticSemaphore_t recovery_mutex_control;
    uint32_t last_admitted_request_id;
    lan_http_ownership_state_t ownership;
    StaticQueue_t queue_control;
    StaticSemaphore_t mutex_control;
    uint8_t queue_storage[sizeof(pending_intent_t)];
    companion_s3_pwa_source_facts_t pwa_facts;
    bool mood_history_initialized;
    bool mood_history_dirty;
    uint32_t mood_history_retry_at_ms;
    companion_s3_online_ai_target_service_t *online_ai_service;
    companion_s3_online_ai_provisioning_owner_t *online_ai_provisioning_owner;
    companion_s3_espclaw_provider_provisioning_owner_t *espclaw_provider_provisioning_owner;
    companion_s3_espclaw_official_wechat_login_target_t *espclaw_official_wechat_login_target;
    companion_s3_wifi_provisioning_owner_t *wifi_provisioning_owner;
    companion_s3_session_bootstrap_target_adapter_t *session_bootstrap_adapter;
    companion_s3_administrator_pairing_t *administrator_pairing;
    companion_s3_owner_identity_target_t *owner_identity;
    companion_s3_member_directory_target_t *member_directory;
    const companion_s3_radio_control_ops_t *radio_control;
    uint32_t session_member_id;
    uint32_t session_member_epoch;
    uint16_t session_permissions;
    bool session_forever;
    int64_t session_expires_at_unix_ms;
    bool clock_anchor_ready;
    int64_t clock_anchor_unix_ms;
    uint64_t clock_anchor_mono_ms;
    companion_s3_xiaozhi_interaction_owner_t *xiaozhi_interaction_owner;
    companion_s3_espclaw_target_bridge_t *espclaw_bridge;
    companion_s3_espclaw_wechat_owner_t *espclaw_wechat_owner;
    companion_s3_espclaw_wechat_target_t *espclaw_wechat_target;
    const httpd_uri_t *wechat_get_uri;
    const httpd_uri_t *wechat_post_uri;
    companion_s3_lan_http_photo_provider_fn photo_provider;
    void *photo_provider_context;
    bool (*video_begin)(void *context, const companion_s3_privacy_context_t *privacy,
                        const companion_s3_video_options_t *options);
    companion_s3_lan_http_photo_provider_fn video_capture;
    bool (*video_end)(void *context);
    void *video_context;
    companion_s3_lan_http_face_observer_fn face_observer;
    void *face_observer_context;
    companion_s3_lan_http_face_operation_fn face_operation;
    void *face_operation_context;
    companion_s3_lan_http_face_assessor_fn face_assessor;
    void *face_assessor_context;
    companion_s3_lan_http_aligned_face_provider_fn aligned_face_provider;
    void *aligned_face_context;
    companion_s3_face_model_deployment_t *face_model_deployment;
    companion_s3_storage_target_adapter_t *tts_storage;
    atomic_bool resource_upload_busy;
    companion_cota_file_store_t *cota_store;
    companion_s3_lan_cota_select_fn cota_select;
    void *cota_select_context;
    companion_s3_lan_cota_select_fn cota_install;
    void *cota_install_context;
    companion_s3_lan_cota_trust_fn cota_trust;
    void *cota_trust_context;
    atomic_bool cota_upload_busy;
    atomic_bool media_busy;
    companion_s3_lan_bootstrap_authorize_fn bootstrap_authorize;
    void *bootstrap_context;
} lan_http_server_context_t;

static lan_http_server_context_t server_context;
static bool lan_discovery_advertised;
static EXT_RAM_BSS_ATTR uint8_t photo_buffer[COMPANION_S3_PWA_PHOTO_FRAME_CAPACITY];
static EXT_RAM_BSS_ATTR uint8_t cota_upload_buffer[COMPANION_COTA_UPLOAD_CHUNK_BYTES];

#define MOOD_HISTORY_NVS_NAMESPACE "mood_week_v1"
#define MOOD_HISTORY_NVS_KEY "history"
#define MOOD_HISTORY_MIN_VALID_UNIX_SECONDS UINT64_C(1577836800)

static bool restore_mood_history(void) {
#if defined(CONFIG_NVS_ENCRYPTION) && CONFIG_NVS_ENCRYPTION
    nvs_handle_t handle;
    uint8_t encoded[COMPANION_S3_MOOD_HISTORY_BLOB_BYTES];
    size_t encoded_length = sizeof(encoded);
    esp_err_t status;
#endif

    if (server_context.mood_history_initialized) {
        return server_context.pwa_facts.mood_persistence_ready;
    }
    server_context.mood_history_initialized = true;
    companion_s3_mood_history_init(&server_context.pwa_facts.mood_history);
#if defined(CONFIG_NVS_ENCRYPTION) && CONFIG_NVS_ENCRYPTION
    status = nvs_open(MOOD_HISTORY_NVS_NAMESPACE, NVS_READONLY, &handle);
    if (status == ESP_ERR_NVS_NOT_FOUND) {
        server_context.pwa_facts.mood_persistence_ready = true;
        server_context.pwa_facts.mood_history_committed = true;
        return true;
    }
    if (status != ESP_OK) {
        return false;
    }
    status = nvs_get_blob(handle, MOOD_HISTORY_NVS_KEY, encoded, &encoded_length);
    nvs_close(handle);
    if (status == ESP_ERR_NVS_NOT_FOUND) {
        server_context.pwa_facts.mood_persistence_ready = true;
        server_context.pwa_facts.mood_history_committed = true;
        return true;
    }
    if (status != ESP_OK || !companion_s3_mood_history_decode(
                                &server_context.pwa_facts.mood_history, encoded, encoded_length)) {
        return false;
    }
    server_context.pwa_facts.mood_persistence_ready = true;
    server_context.pwa_facts.mood_history_committed = true;
    return true;
#else
    return false;
#endif
}

static bool persist_mood_history(const companion_s3_mood_history_t *history) {
#if defined(CONFIG_NVS_ENCRYPTION) && CONFIG_NVS_ENCRYPTION
    nvs_handle_t handle;
    uint8_t encoded[COMPANION_S3_MOOD_HISTORY_BLOB_BYTES];
    esp_err_t status;

    if (!companion_s3_mood_history_encode(history, encoded, sizeof(encoded)) ||
        nvs_open(MOOD_HISTORY_NVS_NAMESPACE, NVS_READWRITE, &handle) != ESP_OK) {
        return false;
    }
    status = nvs_set_blob(handle, MOOD_HISTORY_NVS_KEY, encoded, sizeof(encoded));
    if (status == ESP_OK) {
        status = nvs_commit(handle);
    }
    nvs_close(handle);
    return status == ESP_OK;
#else
    (void)history;
    return false;
#endif
}

static void stop_lan_discovery(void) {
    if (lan_discovery_advertised) {
        const esp_err_t status = mdns_service_remove("_http", "_tcp");
        if (status == ESP_OK || status == ESP_ERR_NOT_FOUND) {
            lan_discovery_advertised = false;
        } else {
            ESP_LOGW(TAG, "LAN discovery removal failed: %s", esp_err_to_name(status));
        }
    }
}

static esp_err_t start_lan_discovery(uint16_t port) {
    uint8_t mac[6];
    char hostname[32];
    char instance[32];
    mdns_txt_item_t txt[] = {{"product", "companion-core"}, {"api", "v1"}};
    esp_err_t status = esp_read_mac(mac, ESP_MAC_WIFI_STA);

    if (status != ESP_OK) {
        return status;
    }
    (void)snprintf(hostname, sizeof(hostname), "companion-%02x%02x%02x", (unsigned)mac[3],
                   (unsigned)mac[4], (unsigned)mac[5]);
    (void)snprintf(instance, sizeof(instance), "Companion-%02x%02x%02x", (unsigned)mac[3],
                   (unsigned)mac[4], (unsigned)mac[5]);
    status = mcp_mdns_init(hostname, instance);
    if (status != ESP_OK) {
        return status;
    }
    stop_lan_discovery();
    if (lan_discovery_advertised) {
        return ESP_FAIL;
    }
    status = mdns_service_add(instance, "_http", "_tcp", port, txt, sizeof(txt) / sizeof(txt[0]));
    if (status == ESP_OK) {
        lan_discovery_advertised = true;
        ESP_LOGI(TAG, "LAN discovery advertised instance=%s port=%u", instance, (unsigned)port);
    }
    return status;
}

/* The photo provider writes transient raw media into one target-owned static
 * buffer.  Clear it with volatile stores so a failed provider or completed
 * response cannot leave the previous frame resident in RAM for a later owner
 * or diagnostic dump. The media lease protects the buffer while runtime
 * admission is
 * independently serialized by runtime_mutex. */
static void clear_photo_buffer(void) {
    volatile uint8_t *photo_bytes = photo_buffer;
    for (size_t index = 0U; index < sizeof(photo_buffer); ++index) {
        photo_bytes[index] = 0U;
    }
}

static bool acquire_media(void) {
    bool expected = false;
    return atomic_compare_exchange_strong(&server_context.media_busy, &expected, true);
}

static void release_media(void) { atomic_store(&server_context.media_busy, false); }

static bool lock_state_gate(void);
static bool unlock_state_gate_or_quarantine(void);

/* Stop admission before waiting. An async copy retains httpd's socket and
 * server storage until
 * completion, so timeout must leave that storage alive. */
static bool wait_media_idle(void) {
    const TickType_t started = xTaskGetTickCount();
    /* Drain any admission that observed the old stop flag while holding the
     * gate but has not
     * yet acquired media. Checking media_busy alone races it. */
    if (!lock_state_gate()) {
        return false;
    }
    if (!unlock_state_gate_or_quarantine()) {
        return false;
    }
    while (atomic_load(&server_context.media_busy)) {
        if (xTaskGetTickCount() - started >= pdMS_TO_TICKS(35000U)) {
            return false;
        }
        vTaskDelay(1U);
    }
    return true;
}

/* Policy admission intentionally consumes a temporary grant or rate-limit
 * slot.  On a later provider/scheduler failure, restore only the runtime
 * reservation state while retaining that already-admitted policy mutation. */
static void
restore_photo_runtime_snapshot(companion_s3_lan_http_runtime_t *runtime,
                               const companion_s3_lan_http_runtime_t *snapshot,
                               const companion_s3_remote_policy_state_t *admitted_policy) {
    if (runtime == NULL || snapshot == NULL || admitted_policy == NULL) {
        return;
    }
    *runtime = *snapshot;
    runtime->policy = *admitted_policy;
}

/* Forward declarations for the serialized WeChat ingress API, which is
 * defined beside the other pre-start binding functions. */
static bool lock_state_gate(void);
static bool unlock_state_gate_or_quarantine(void);
static bool release_runtime_and_state(SemaphoreHandle_t runtime_mutex);

static void restore_espclaw_policy(const companion_s3_remote_policy_state_t *snapshot) {
    if (server_context.espclaw_bridge != NULL && snapshot != NULL) {
        server_context.espclaw_bridge->agent.policy = *snapshot;
    }
}

static bool espclaw_enqueue_frame(void *context, const uint8_t *frame, size_t frame_length,
                                  uint32_t request_id) {
    companion_s3_lan_http_runtime_t snapshot;
    companion_uart_frame_t decoded;
    pending_intent_t pending = {0};
    bool reservation_required;

    (void)context;
    if (server_context.runtime == NULL || server_context.queue == NULL || frame == NULL ||
        frame_length != COMPANION_UART_INTENT_FRAME_SIZE || request_id == 0U ||
        companion_uart_decode_intent(frame, frame_length, &decoded) != COMPANION_UART_OK ||
        decoded.request_id != request_id || decoded.sequence == 0U ||
        uxQueueSpacesAvailable(server_context.queue) == 0U ||
        request_id <= server_context.last_admitted_request_id) {
        return false;
    }
    reservation_required = decoded.intent == COMPANION_INTENT_PHOTO_REQUEST ||
                           decoded.intent == COMPANION_INTENT_SPEAK;
    snapshot = *server_context.runtime;
    if (reservation_required) {
        if (server_context.runtime->active_request_id != 0U) {
            return false;
        }
        const companion_s3_scheduler_result_t scheduler_result = companion_s3_scheduler_select(
            &server_context.runtime->scheduler,
            decoded.intent == COMPANION_INTENT_PHOTO_REQUEST ? COMPANION_S3_MODE_REMOTE_OBSERVATION
                                                             : COMPANION_S3_MODE_CONVERSATION,
            decoded.intent == COMPANION_INTENT_PHOTO_REQUEST
                ? COMPANION_S3_SERVICE_IMAGE_CAPTURE_OR_UPLOAD
                : COMPANION_S3_SERVICE_VOICE_SESSION);
        if (!scheduler_result.accepted) {
            return false;
        }
        server_context.runtime->active_request_id = request_id;
        server_context.runtime->last_sequence = decoded.sequence;
    }
    pending.request_id = request_id;
    pending.length = frame_length;
    pending.reservation_required = reservation_required;
    pending.admission_generation = server_context.runtime->admission_generation;
    (void)memcpy(pending.frame, frame, frame_length);
    if (xQueueSend(server_context.queue, &pending, 0U) != pdTRUE) {
        *server_context.runtime = snapshot;
        return false;
    }
    server_context.last_admitted_request_id = request_id;
    ESP_LOGI(TAG, "Intent queue admitted request=%lu sequence=%lu intent=%u generation=%lu",
             (unsigned long)request_id, (unsigned long)decoded.sequence,
             (unsigned int)decoded.intent, (unsigned long)pending.admission_generation);
    return true;
}

/* FreeRTOS does not guarantee that a failed mutex give transfers ownership.
 * Once either static lifecycle semaphore reaches that state, no task may take
 * it again and the server instance cannot be cleaned up or restarted safely. */
static void mark_terminal_handoff_failure(void) {
    atomic_store(&server_context.stopping, true);
    atomic_store(&server_context.quarantined, true);
    atomic_store(&server_context.terminal_handoff_failure, true);
}

typedef struct {
    bool success;
    bool committed;
} lan_http_discard_result_t;

typedef struct {
    httpd_handle_t server;
    companion_s3_lan_http_runtime_t *runtime;
    QueueHandle_t queue;
    SemaphoreHandle_t runtime_mutex;
    bool stopping;
    bool quarantined;
    bool server_stopped;
    bool quarantine_drained;
    lan_http_ownership_state_t ownership;
} server_context_cleanup_snapshot_t;

/* The recovery mutex is a lifetime-stable owner for quarantine and retired
 * completion state. It remains usable after runtime_mutex handoff failure;
 * recovery paths never hold it while waiting in httpd_stop, so a returning
 * HTTP handler can publish its recovery token without deadlocking shutdown. */

bool companion_s3_lan_http_server_is_attached(void) { return server_context.server != NULL; }

bool companion_s3_lan_http_server_bind_bootstrap_authorizer(
    companion_s3_lan_bootstrap_authorize_fn authorize, void *context) {
    if (authorize == NULL || server_context.server != NULL || server_context.runtime != NULL) {
        return false;
    }
    server_context.bootstrap_authorize = authorize;
    server_context.bootstrap_context = context;
    return true;
}

bool companion_s3_lan_http_server_bind_wechat_webhook(const httpd_uri_t *get_uri,
                                                      const httpd_uri_t *post_uri) {
    if (get_uri == NULL || post_uri == NULL || server_context.server != NULL ||
        server_context.runtime != NULL || atomic_load(&server_context.terminal_handoff_failure) ||
        get_uri->handler == NULL || post_uri->handler == NULL || get_uri->uri == NULL ||
        post_uri->uri == NULL || get_uri->method != HTTP_GET || post_uri->method != HTTP_POST) {
        return false;
    }
    server_context.wechat_get_uri = get_uri;
    server_context.wechat_post_uri = post_uri;
    return true;
}

bool companion_s3_lan_http_server_bind_online_ai_service(
    companion_s3_online_ai_target_service_t *service) {
    if (service == NULL || server_context.server != NULL || server_context.runtime != NULL ||
        atomic_load(&server_context.terminal_handoff_failure)) {
        return false;
    }
    server_context.online_ai_service = service;
    return true;
}

bool companion_s3_lan_http_server_bind_online_ai_provisioning_owner(
    companion_s3_online_ai_provisioning_owner_t *owner) {
    if (owner == NULL || !owner->initialized || server_context.server != NULL ||
        server_context.runtime != NULL || atomic_load(&server_context.terminal_handoff_failure)) {
        return false;
    }
    server_context.online_ai_provisioning_owner = owner;
    return true;
}

bool companion_s3_lan_http_server_bind_espclaw_provider_provisioning_owner(
    companion_s3_espclaw_provider_provisioning_owner_t *owner) {
    if (owner == NULL || !owner->initialized || server_context.server != NULL ||
        server_context.runtime != NULL || atomic_load(&server_context.terminal_handoff_failure)) {
        return false;
    }
    server_context.espclaw_provider_provisioning_owner = owner;
    return true;
}

bool companion_s3_lan_http_server_bind_espclaw_official_wechat_login_target(
    companion_s3_espclaw_official_wechat_login_target_t *target) {
    if (target == NULL || !target->initialized || server_context.server != NULL ||
        server_context.runtime != NULL || atomic_load(&server_context.terminal_handoff_failure)) {
        return false;
    }
    server_context.espclaw_official_wechat_login_target = target;
    return true;
}

bool companion_s3_lan_http_server_bind_wifi_provisioning_owner(
    companion_s3_wifi_provisioning_owner_t *owner) {
    if (owner == NULL || !owner->initialized || server_context.server != NULL ||
        server_context.runtime != NULL || atomic_load(&server_context.terminal_handoff_failure)) {
        return false;
    }
    server_context.wifi_provisioning_owner = owner;
    return true;
}

bool companion_s3_lan_http_server_bind_session_bootstrap_adapter(
    companion_s3_session_bootstrap_target_adapter_t *adapter) {
    if (adapter == NULL || !adapter->initialized || server_context.server != NULL ||
        server_context.runtime != NULL || atomic_load(&server_context.terminal_handoff_failure)) {
        return false;
    }
    server_context.session_bootstrap_adapter = adapter;
    return true;
}

bool companion_s3_lan_http_server_bind_administrator_pairing(
    companion_s3_administrator_pairing_t *pairing) {
    if (pairing == NULL || !pairing->initialized || server_context.server != NULL ||
        server_context.runtime != NULL || atomic_load(&server_context.terminal_handoff_failure)) {
        return false;
    }
    server_context.administrator_pairing = pairing;
    return true;
}

bool companion_s3_lan_http_server_bind_owner_identity(companion_s3_owner_identity_target_t *owner) {
    if (owner == NULL || !owner->identity.initialized || server_context.server != NULL ||
        server_context.runtime != NULL || atomic_load(&server_context.terminal_handoff_failure)) {
        return false;
    }
    server_context.owner_identity = owner;
    return true;
}

bool companion_s3_lan_http_server_bind_member_directory(
    companion_s3_member_directory_target_t *members) {
    if (members == NULL || !members->directory.initialized || server_context.server != NULL ||
        server_context.runtime != NULL || atomic_load(&server_context.terminal_handoff_failure)) {
        return false;
    }
    server_context.member_directory = members;
    return true;
}

bool companion_s3_lan_http_server_bind_radio_control(const companion_s3_radio_control_ops_t *ops) {
    if (ops == NULL || ops->observe == NULL || server_context.server != NULL ||
        server_context.runtime != NULL || atomic_load(&server_context.terminal_handoff_failure)) {
        return false;
    }
    server_context.radio_control = ops;
    return true;
}

bool companion_s3_lan_http_server_bind_xiaozhi_interaction_owner(
    companion_s3_xiaozhi_interaction_owner_t *owner) {
    if (owner == NULL || !owner->initialized || server_context.server != NULL ||
        server_context.runtime != NULL || atomic_load(&server_context.terminal_handoff_failure)) {
        return false;
    }
    server_context.xiaozhi_interaction_owner = owner;
    return true;
}

bool companion_s3_lan_http_server_bind_espclaw_bridge(
    companion_s3_espclaw_target_bridge_t *bridge) {
    if (bridge == NULL || server_context.server != NULL || server_context.runtime != NULL ||
        atomic_load(&server_context.terminal_handoff_failure)) {
        return false;
    }
    if (!companion_s3_espclaw_target_bridge_init(bridge, espclaw_enqueue_frame, NULL)) {
        return false;
    }
    server_context.espclaw_bridge = bridge;
    return true;
}

bool companion_s3_lan_http_server_bind_espclaw_wechat_owner(
    companion_s3_espclaw_wechat_owner_t *owner) {
    if (owner == NULL || !owner->initialized || server_context.server != NULL ||
        server_context.runtime != NULL || atomic_load(&server_context.terminal_handoff_failure)) {
        return false;
    }
    server_context.espclaw_wechat_owner = owner;
    return true;
}

bool companion_s3_lan_http_server_bind_espclaw_wechat_target(
    companion_s3_espclaw_wechat_target_t *target) {
    if (target == NULL || !target->initialized || server_context.server != NULL ||
        server_context.runtime != NULL || atomic_load(&server_context.terminal_handoff_failure)) {
        return false;
    }
    server_context.espclaw_wechat_target = target;
    return true;
}

bool companion_s3_lan_http_server_bind_video_provider(
    bool (*begin)(void *context, const companion_s3_privacy_context_t *privacy,
                  const companion_s3_video_options_t *options),
    companion_s3_lan_http_photo_provider_fn capture, bool (*end)(void *context), void *context) {
    if (begin == NULL || capture == NULL || end == NULL || server_context.server != NULL ||
        server_context.runtime != NULL) {
        return false;
    }
    server_context.video_begin = begin;
    server_context.video_capture = capture;
    server_context.video_end = end;
    server_context.video_context = context;
    return true;
}

bool companion_s3_lan_http_server_bind_face_model_deployment(
    companion_s3_face_model_deployment_t *deployment) {
    if (deployment == NULL || server_context.server != NULL || server_context.runtime != NULL ||
        atomic_load(&server_context.terminal_handoff_failure)) {
        return false;
    }
    server_context.face_model_deployment = deployment;
    return true;
}

bool companion_s3_lan_http_server_bind_tts_storage(companion_s3_storage_target_adapter_t *storage) {
    if (storage == NULL || server_context.server != NULL || server_context.runtime != NULL ||
        atomic_load(&server_context.terminal_handoff_failure)) {
        return false;
    }
    server_context.tts_storage = storage;
    return true;
}

bool companion_s3_lan_http_server_bind_alarm_storage(companion_s3_storage_target_adapter_t *storage,
                                                     companion_s3_sd_storage_backend_t *backend) {
    if (server_context.server != NULL || server_context.runtime != NULL ||
        atomic_load(&server_context.terminal_handoff_failure)) {
        return false;
    }
    return companion_s3_alarm_target_init(storage, backend, &server_context.resource_upload_busy);
}

bool companion_s3_lan_http_server_bind_cota_store(struct companion_cota_file_store *store) {
    if (store == NULL || server_context.server != NULL || server_context.runtime != NULL ||
        atomic_load(&server_context.terminal_handoff_failure)) {
        return false;
    }
    server_context.cota_store = store;
    return true;
}

bool companion_s3_lan_http_server_bind_cota_selection(companion_s3_lan_cota_select_fn submit,
                                                      void *context) {
    if (submit == NULL || server_context.server != NULL || server_context.runtime != NULL ||
        atomic_load(&server_context.terminal_handoff_failure)) {
        return false;
    }
    server_context.cota_select = submit;
    server_context.cota_select_context = context;
    return true;
}

bool companion_s3_lan_http_server_bind_cota_installation(companion_s3_lan_cota_select_fn submit,
                                                         void *context) {
    if (submit == NULL || server_context.server != NULL || server_context.runtime != NULL ||
        atomic_load(&server_context.terminal_handoff_failure)) {
        return false;
    }
    server_context.cota_install = submit;
    server_context.cota_install_context = context;
    return true;
}

bool companion_s3_lan_http_server_bind_cota_trust(companion_s3_lan_cota_trust_fn submit,
                                                  void *context) {
    if (submit == NULL || server_context.server != NULL || server_context.runtime != NULL ||
        atomic_load(&server_context.terminal_handoff_failure)) {
        return false;
    }
    server_context.cota_trust = submit;
    server_context.cota_trust_context = context;
    return true;
}

bool companion_s3_lan_http_server_bind_aligned_face_provider(
    companion_s3_lan_http_aligned_face_provider_fn provider, void *context) {
    if (provider == NULL || server_context.server != NULL || server_context.runtime != NULL) {
        return false;
    }
    server_context.aligned_face_provider = provider;
    server_context.aligned_face_context = context;
    return true;
}

bool companion_s3_lan_http_server_bind_face_assessor(
    companion_s3_lan_http_face_assessor_fn assessor, void *context) {
    if (assessor == NULL || server_context.server != NULL || server_context.runtime != NULL) {
        return false;
    }
    server_context.face_assessor = assessor;
    server_context.face_assessor_context = context;
    return true;
}

bool companion_s3_lan_http_server_bind_face_observer(
    companion_s3_lan_http_face_observer_fn observer, void *context) {
    if (observer == NULL) {
        return false;
    }
    server_context.face_observer = observer;
    server_context.face_observer_context = context;
    return true;
}

bool companion_s3_lan_http_server_bind_face_operation(
    companion_s3_lan_http_face_operation_fn operation, void *context) {
    if (operation == NULL || server_context.server != NULL || server_context.runtime != NULL ||
        atomic_load(&server_context.terminal_handoff_failure)) {
        return false;
    }
    server_context.face_operation = operation;
    server_context.face_operation_context = context;
    return true;
}

bool companion_s3_lan_http_server_bind_photo_provider(
    companion_s3_lan_http_photo_provider_fn provider, void *context) {
    if (provider == NULL || server_context.server != NULL || server_context.runtime != NULL ||
        atomic_load(&server_context.terminal_handoff_failure)) {
        return false;
    }
    server_context.photo_provider = provider;
    server_context.photo_provider_context = context;
    return true;
}

bool companion_s3_lan_http_server_submit_wechat(const companion_s3_wechat_message_view_t *message,
                                                companion_s3_espclaw_target_result_t *result) {
    companion_s3_espclaw_target_bridge_t *bridge;
    SemaphoreHandle_t runtime_mutex;
    bool accepted;

    if (result == NULL || message == NULL || !lock_state_gate()) {
        return false;
    }
    bridge = server_context.espclaw_bridge;
    runtime_mutex = server_context.runtime_mutex;
    if (server_context.server == NULL || bridge == NULL || runtime_mutex == NULL ||
        server_context.quarantined || xSemaphoreTake(runtime_mutex, 0U) != pdTRUE) {
        (void)unlock_state_gate_or_quarantine();
        return false;
    }
    *result = companion_s3_espclaw_target_bridge_submit_wechat(bridge, message);
    accepted = result->accepted;
    if (!release_runtime_and_state(runtime_mutex)) {
        return false;
    }
    return accepted;
}

static void clear_taken_request(void) { ownership_clear_taken(&server_context.ownership); }

/* The state gate is acquired before runtime_mutex by every normal adapter
 * operation and by lifecycle selection. It remains held through the runtime
 * handoff, so a failed give cannot race a lifecycle owner that is about to
 * commit to an unbounded runtime-mutex take. */
static bool lock_state_gate(void) {
    return !atomic_load(&server_context.terminal_handoff_failure) &&
           server_context.state_gate != NULL &&
           xSemaphoreTake(server_context.state_gate, 0U) == pdTRUE;
}

static bool unlock_state_gate(void) {
    if (server_context.state_gate == NULL) {
        return false;
    }
    for (unsigned int attempt = 0U; attempt < COMPANION_S3_LAN_HTTP_START_STOP_ATTEMPTS;
         ++attempt) {
        if (xSemaphoreGive(server_context.state_gate) == pdTRUE) {
            return true;
        }
    }
    return false;
}

static bool unlock_state_gate_or_quarantine(void) {
    if (unlock_state_gate()) {
        return true;
    }
    mark_terminal_handoff_failure();
    return false;
}

/* Public adapter operations are nonblocking. A busy recovery lock is reported
 * immediately; lifecycle callers retry through their bounded state machine. */
static bool lock_recovery(void) {
    return !atomic_load(&server_context.terminal_handoff_failure) &&
           server_context.recovery_mutex != NULL &&
           xSemaphoreTake(server_context.recovery_mutex, 0U) == pdTRUE;
}

static bool unlock_recovery(void) {
    if (server_context.recovery_mutex == NULL) {
        return false;
    }
    for (unsigned int attempt = 0U; attempt < COMPANION_S3_LAN_HTTP_START_STOP_ATTEMPTS;
         ++attempt) {
        if (xSemaphoreGive(server_context.recovery_mutex) == pdTRUE) {
            return true;
        }
    }
    return false;
}

/* A failed recovery give leaves mutex ownership ambiguous. Retain all state,
 * publish terminal quarantine, and refuse every later lifecycle operation. */
static bool unlock_recovery_or_quarantine(void) {
    if (unlock_recovery()) {
        return true;
    }
    mark_terminal_handoff_failure();
    return false;
}

/* Preserve one stopped-generation completion token. Restart is refused while
 * it is pending so a reused client request ID cannot release a new instance's
 * reservation. The token is cleared only by the matching late completion. */
static void record_retired_request_locked(void) {
    ownership_record_retired(&server_context.ownership);
}

static uint32_t next_admission_generation(uint32_t generation) {
    return generation == UINT32_MAX ? 1U : generation + 1U;
}

static bool give_runtime_mutex(SemaphoreHandle_t runtime_mutex) {
    if (runtime_mutex == NULL) {
        return false;
    }
    for (unsigned int attempt = 0U; attempt < COMPANION_S3_LAN_HTTP_START_STOP_ATTEMPTS;
         ++attempt) {
        if (xSemaphoreGive(runtime_mutex) == pdTRUE) {
            return true;
        }
    }
    return false;
}

/* A failed mutex handoff is not an ordinary request rejection. The owning
 * task may have already committed queue or reservation state, and the mutex
 * cannot be safely assumed to be available to another task. Quarantine keeps
 * the adapter fail-closed while stop retains the direct recovery boundary. */
static bool give_runtime_mutex_or_quarantine(SemaphoreHandle_t runtime_mutex) {
    if (give_runtime_mutex(runtime_mutex)) {
        return true;
    }
    atomic_store(&server_context.stopping, true);
    atomic_store(&server_context.quarantined, true);
    return false;
}

/* Callers reached through runtime_lock own both gates. Return the runtime
 * mutex first, then the state gate, preserving the acquisition order used by
 * lifecycle operations. A failed state-gate handoff is terminal. */
static bool release_runtime_and_state(SemaphoreHandle_t runtime_mutex) {
    bool runtime_unlocked = give_runtime_mutex_or_quarantine(runtime_mutex);
    bool state_unlocked = unlock_state_gate_or_quarantine();

    return runtime_unlocked && state_unlocked;
}

static void clear_server_context_locked(void) {
    server_context.server = NULL;
    server_context.runtime = NULL;
    server_context.queue = NULL;
    server_context.runtime_mutex = NULL;
    server_context.espclaw_bridge = NULL;
    server_context.session_member_id = 0U;
    server_context.session_member_epoch = 0U;
    server_context.session_permissions = 0U;
    server_context.session_forever = true;
    server_context.session_expires_at_unix_ms = 0;
    atomic_store(&server_context.stopping, false);
    atomic_store(&server_context.quarantined, false);
    atomic_store(&server_context.server_stopped, false);
    atomic_store(&server_context.quarantine_drained, false);
    ownership_clear_recovery(&server_context.ownership);
    ownership_clear_malformed(&server_context.ownership);
    /* Retired completion ownership intentionally survives a stopped instance. */
    clear_taken_request();
}

static void capture_server_context_snapshot(server_context_cleanup_snapshot_t *snapshot) {
    if (snapshot == NULL) {
        return;
    }
    snapshot->server = server_context.server;
    snapshot->runtime = server_context.runtime;
    snapshot->queue = server_context.queue;
    snapshot->runtime_mutex = server_context.runtime_mutex;
    snapshot->stopping = atomic_load(&server_context.stopping);
    snapshot->quarantined = atomic_load(&server_context.quarantined);
    snapshot->server_stopped = atomic_load(&server_context.server_stopped);
    snapshot->quarantine_drained = atomic_load(&server_context.quarantine_drained);
    snapshot->ownership = server_context.ownership;
}

static void restore_server_context_snapshot(const server_context_cleanup_snapshot_t *snapshot) {
    if (snapshot == NULL) {
        return;
    }
    server_context.server = snapshot->server;
    server_context.runtime = snapshot->runtime;
    server_context.queue = snapshot->queue;
    server_context.runtime_mutex = snapshot->runtime_mutex;
    atomic_store(&server_context.stopping, snapshot->stopping);
    atomic_store(&server_context.quarantined, snapshot->quarantined);
    atomic_store(&server_context.server_stopped, snapshot->server_stopped);
    atomic_store(&server_context.quarantine_drained, snapshot->quarantine_drained);
    server_context.ownership = snapshot->ownership;
}

/* Caller holds recovery_mutex. Cleanup is provisional until the final give
 * succeeds. A failed give restores every detached handle and ownership token,
 * then permanently disables this server instance. */
static bool finalize_server_context_after_recovery_handoff(void) {
    server_context_cleanup_snapshot_t snapshot;

    capture_server_context_snapshot(&snapshot);
    clear_server_context_locked();
    if (unlock_recovery_or_quarantine()) {
        return true;
    }
    restore_server_context_snapshot(&snapshot);
    mark_terminal_handoff_failure();
    return false;
}

static bool clear_server_context(void) {
    if (server_context.recovery_mutex == NULL) {
        clear_server_context_locked();
        return true;
    }
    if (!lock_recovery()) {
        return false;
    }
    return finalize_server_context_after_recovery_handoff();
}

static bool rollback_admitted_intent(companion_s3_lan_http_runtime_t *runtime, QueueHandle_t queue,
                                     const companion_s3_lan_http_runtime_t *snapshot,
                                     uint32_t request_id) {
    pending_intent_t pending;

    if (runtime == NULL || queue == NULL || snapshot == NULL || request_id == 0U ||
        xQueuePeek(queue, &pending, 0U) != pdTRUE || pending.request_id != request_id ||
        xQueueReceive(queue, &pending, 0U) != pdTRUE) {
        return false;
    }
    *runtime = *snapshot;
    return true;
}

static void record_recovery_request(uint32_t request_id, bool reservation_required) {
    ownership_record_recovery(&server_context.ownership, request_id, reservation_required);
}

/* Recover a committed admission when the queue handoff itself could not be
 * rolled back. A queue cancellation may already have released the scheduler;
 * in that case an inactive reservation is an acknowledged release, not an
 * error. Caller holds recovery_mutex. */
static bool acknowledge_recovery_request(companion_s3_lan_http_runtime_t *runtime) {
    uint32_t request_id = server_context.ownership.recovery_request_id;

    if (request_id == 0U) {
        server_context.ownership.recovery_reservation_required = false;
        return true;
    }
    if (!server_context.ownership.recovery_reservation_required) {
        ownership_clear_recovery(&server_context.ownership);
        return true;
    }
    if (runtime == NULL) {
        return false;
    }
    if (runtime->active_request_id == 0U) {
        ownership_clear_recovery(&server_context.ownership);
        return true;
    }
    if (runtime->active_request_id != request_id ||
        !companion_s3_lan_http_runtime_release(runtime, request_id)) {
        return false;
    }
    ownership_clear_recovery(&server_context.ownership);
    return true;
}

static void record_malformed_request(const pending_intent_t *pending,
                                     const companion_s3_lan_http_runtime_t *runtime) {
    if (pending == NULL || runtime == NULL) {
        return;
    }
    ownership_record_malformed(&server_context.ownership, pending->request_id,
                               pending->reservation_required, runtime->active_request_id);
}

/* A zero-ID item cannot be passed to completion. Remove it from the queue,
 * retain a recoverable reservation token, and let the lifecycle owner retry
 * the release under the recovery boundary. This consumes the poison item even
 * when the first release attempt fails. Caller holds recovery_mutex. */
static bool acknowledge_malformed_request(companion_s3_lan_http_runtime_t *runtime) {
    uint32_t request_id;

    if (!server_context.ownership.malformed_request_pending) {
        return true;
    }
    if (!server_context.ownership.malformed_reservation_required) {
        ownership_clear_malformed(&server_context.ownership);
        return true;
    }
    request_id = server_context.ownership.malformed_reservation_request_id;
    if (runtime == NULL || request_id == 0U || runtime->active_request_id == 0U) {
        ownership_clear_malformed(&server_context.ownership);
        return true;
    }
    if (runtime->active_request_id != request_id ||
        !companion_s3_lan_http_runtime_release(runtime, request_id)) {
        return false;
    }
    ownership_clear_malformed(&server_context.ownership);
    return true;
}

/* The lifecycle owner normally drains this queue through take/complete. A
 * direct server stop still owns the final cancellation boundary, so it must
 * release a queued reservation before discarding the queue handle. Caller
 * holds recovery_mutex. */
static bool discard_queued_intent_locked(companion_s3_lan_http_runtime_t *runtime,
                                         QueueHandle_t queue, lan_http_discard_result_t *result) {
    pending_intent_t pending;

    if (result == NULL) {
        return false;
    }
    result->success = false;
    result->committed = false;
    if (runtime == NULL || queue == NULL) {
        return true;
    }
    if (xQueuePeek(queue, &pending, 0U) != pdTRUE) {
        result->success = true;
        result->committed = true;
        return true;
    }
    if (pending.request_id == 0U) {
        if (xQueueReceive(queue, &pending, 0U) != pdTRUE) {
            return true;
        }
        result->committed = true;
        record_malformed_request(&pending, runtime);
        result->success = acknowledge_malformed_request(runtime);
        return true;
    }
    if (pending.reservation_required && runtime->active_request_id != 0U &&
        runtime->active_request_id != pending.request_id) {
        return true;
    }
    if (pending.reservation_required && runtime->active_request_id == pending.request_id &&
        !companion_s3_lan_http_runtime_release(runtime, pending.request_id)) {
        return true;
    }
    /* Releasing the reservation is a committed ownership side effect even if
     * the queue receive or the recovery-lock handoff fails afterward. */
    result->committed = true;
    if (xQueueReceive(queue, &pending, 0U) != pdTRUE) {
        return true;
    }
    result->success = true;
    return true;
}

/* Normal adapter operations take runtime_mutex first, then this stable
 * ownership lock. Quarantine shutdown calls the locked form directly because
 * the runtime mutex is intentionally unusable on that path. */
static lan_http_discard_result_t discard_queued_intent(companion_s3_lan_http_runtime_t *runtime,
                                                       QueueHandle_t queue) {
    lan_http_discard_result_t result = {false, false};

    if (runtime == NULL || queue == NULL || !lock_recovery()) {
        return result;
    }
    (void)discard_queued_intent_locked(runtime, queue, &result);
    if (!unlock_recovery_or_quarantine()) {
        /* The queue/release transaction may already be committed. Quarantine
         * the adapter and let the lifecycle owner drain the retained state;
         * callers must not restore a snapshot over that committed state. */
        result.success = false;
    }
    return result;
}

/* A taken reservation may already have been released before a failed mutex
 * handoff. Treat that state as an acknowledged release while retaining the
 * request ID until the mutex is successfully returned. Caller holds
 * recovery_mutex. */
static bool acknowledge_taken_request(companion_s3_lan_http_runtime_t *runtime) {
    if (runtime == NULL) {
        return false;
    }
    if (server_context.ownership.taken_request_id == 0U) {
        return true;
    }
    if (!server_context.ownership.taken_reservation_required || runtime->active_request_id == 0U) {
        server_context.ownership.taken_reservation_required = false;
        return true;
    }
    if (runtime->active_request_id != server_context.ownership.taken_request_id ||
        !companion_s3_lan_http_runtime_release(runtime,
                                               server_context.ownership.taken_request_id)) {
        return false;
    }
    server_context.ownership.taken_reservation_required = false;
    return true;
}

/* A mutex handoff failure leaves the static mutex ownership ambiguous. Once
 * the failed operation has returned, no new adapter operation is admitted;
 * stop may therefore recover the queue and taken-request ownership directly,
 * then detach the listener without taking the quarantined mutex again. */
static esp_err_t stop_quarantined_server(void) {
    esp_err_t status;
    httpd_handle_t server;
    companion_s3_lan_http_runtime_t *runtime;
    QueueHandle_t queue;
    lan_http_discard_result_t discard_result;
    bool already_stopped;

    atomic_store(&server_context.stopping, true);
    stop_lan_discovery();
    if (!wait_media_idle() || atomic_load(&server_context.terminal_handoff_failure) ||
        !lock_recovery()) {
        return ESP_FAIL;
    }
    server = server_context.server;
    runtime = server_context.runtime;
    queue = server_context.queue;
    if (server == NULL && queue == NULL && server_context.runtime_mutex == NULL) {
        atomic_store(&server_context.quarantine_drained, true);
        return finalize_server_context_after_recovery_handoff() ? ESP_OK : ESP_FAIL;
    }
    if (server == NULL || runtime == NULL || queue == NULL) {
        (void)unlock_recovery_or_quarantine();
        return ESP_ERR_INVALID_STATE;
    }
    atomic_store(&server_context.stopping, true);
    (void)discard_queued_intent_locked(runtime, queue, &discard_result);
    if (!discard_result.success || !acknowledge_taken_request(runtime) ||
        !acknowledge_malformed_request(runtime) || !acknowledge_recovery_request(runtime)) {
        (void)unlock_recovery_or_quarantine();
        return ESP_FAIL;
    }
    atomic_store(&server_context.quarantine_drained, true);
    already_stopped = server_context.server_stopped;
    if (!unlock_recovery_or_quarantine()) {
        return ESP_FAIL;
    }
    status = already_stopped ? ESP_OK : httpd_stop(server);
    if (status != ESP_OK) {
        return status;
    }
    /* Record detachment before any recovery-lock retry can fail. A later stop
     * attempt must not call httpd_stop again for an already detached handle. */
    atomic_store(&server_context.server_stopped, true);
    if (!lock_recovery()) {
        return ESP_FAIL;
    }
    /* A handler that was already returning when quarantine started may have
     * published its recovery token after the first drain. Reconcile it again
     * after HTTP detachment, while no handler can add new ownership. */
    if (!acknowledge_recovery_request(server_context.runtime) ||
        !acknowledge_malformed_request(server_context.runtime)) {
        (void)unlock_recovery_or_quarantine();
        return ESP_FAIL;
    }
    record_retired_request_locked();
    clear_taken_request();
    return finalize_server_context_after_recovery_handoff() ? ESP_OK : ESP_FAIL;
}

static esp_err_t abort_started_server(void) {
    esp_err_t status = ESP_FAIL;

    /* Close admission before asking httpd to detach so no new handler can
     * observe a context that is being abandoned by startup. */
    atomic_store(&server_context.stopping, true);
    stop_lan_discovery();
    if (!wait_media_idle()) {
        return ESP_ERR_TIMEOUT;
    }
    for (unsigned int attempt = 0U; attempt < COMPANION_S3_LAN_HTTP_START_STOP_ATTEMPTS;
         ++attempt) {
        status = httpd_stop(server_context.server);
        if (status == ESP_OK) {
            /* Record detachment before cleanup so a cleanup failure can be
             * retried without issuing httpd_stop against an already detached
             * handle. */
            atomic_store(&server_context.server_stopped, true);
            return clear_server_context() ? ESP_OK : ESP_FAIL;
        }
    }
    return status;
}

static bool parse_session_id(httpd_req_t *http_request, uint32_t *session_id) {
    char header[16];
    size_t length;
    uint32_t value = 0U;

    if (http_request == NULL || session_id == NULL ||
        httpd_req_get_hdr_value_str(http_request, COMPANION_S3_LAN_HTTP_SESSION_HEADER, header,
                                    sizeof(header)) != ESP_OK) {
        return false;
    }
    length = strlen(header);
    if (length == 0U || length > 10U) {
        return false;
    }
    for (size_t index = 0U; index < length; ++index) {
        uint32_t digit;
        if (header[index] < '0' || header[index] > '9') {
            return false;
        }
        digit = (uint32_t)(header[index] - '0');
        if (value > (UINT32_MAX - digit) / 10U) {
            return false;
        }
        value = value * 10U + digit;
    }
    if (value == 0U) {
        return false;
    }
    *session_id = value;
    return true;
}

static bool establish_bootstrap_session(httpd_req_t *http_request, uint32_t now_ms,
                                        uint32_t *session_id) {
    char key[64] = {0};
    size_t length;

    if (http_request == NULL || session_id == NULL || server_context.bootstrap_authorize == NULL ||
        httpd_req_get_hdr_value_str(http_request, "X-Companion-Bootstrap-Key", key, sizeof(key)) !=
            ESP_OK) {
        return false;
    }
    length = strlen(key);
    if (!server_context.bootstrap_authorize(server_context.bootstrap_context, key, length, now_ms,
                                            session_id)) {
        return false;
    }
    return companion_s3_lan_http_server_set_session(COMPANION_ROLE_ADMINISTRATOR, *session_id,
                                                    now_ms, false);
}

static bool parse_request_id_query(httpd_req_t *http_request, uint32_t *request_id) {
    char query[96];
    char value[16];
    size_t length;
    uint32_t parsed = 0U;

    if (http_request == NULL || request_id == NULL ||
        (length = httpd_req_get_url_query_len(http_request)) == 0U || length >= sizeof(query) ||
        httpd_req_get_url_query_str(http_request, query, sizeof(query)) != ESP_OK ||
        httpd_query_key_value(query, "requestId", value, sizeof(value)) != ESP_OK) {
        return false;
    }
    length = strlen(value);
    if (length == 0U || length > 10U) {
        return false;
    }
    for (size_t index = 0U; index < length; ++index) {
        uint32_t digit;
        if (value[index] < '0' || value[index] > '9') {
            return false;
        }
        digit = (uint32_t)(value[index] - '0');
        if (parsed > (UINT32_MAX - digit) / 10U) {
            return false;
        }
        parsed = parsed * 10U + digit;
    }
    if (parsed == 0U) {
        return false;
    }
    *request_id = parsed;
    return true;
}

static bool parse_video_query(httpd_req_t *http_request, uint32_t *fps, uint32_t *frames,
                              companion_s3_video_options_t *options) {
    char query[96];
    char value[16];
    size_t length;
    uint32_t parsed;

    if (http_request == NULL || fps == NULL || frames == NULL ||
        (length = httpd_req_get_url_query_len(http_request)) == 0U || length >= sizeof(query) ||
        httpd_req_get_url_query_str(http_request, query, sizeof(query)) != ESP_OK) {
        return false;
    }
    if (httpd_query_key_value(query, "fps", value, sizeof(value)) != ESP_OK) {
        return false;
    }
    length = strlen(value);
    if (length == 0U || length > 10U) {
        return false;
    }
    parsed = 0U;
    for (size_t index = 0U; index < length; ++index) {
        uint32_t digit;
        if (value[index] < '0' || value[index] > '9') {
            return false;
        }
        digit = (uint32_t)(value[index] - '0');
        if (parsed > (UINT32_MAX - digit) / 10U) {
            return false;
        }
        parsed = parsed * 10U + digit;
    }
    *fps = parsed;
    if (httpd_query_key_value(query, "frames", value, sizeof(value)) != ESP_OK) {
        return false;
    }
    length = strlen(value);
    if (length == 0U || length > 10U) {
        return false;
    }
    parsed = 0U;
    for (size_t index = 0U; index < length; ++index) {
        uint32_t digit;
        if (value[index] < '0' || value[index] > '9') {
            return false;
        }
        digit = (uint32_t)(value[index] - '0');
        if (parsed > (UINT32_MAX - digit) / 10U) {
            return false;
        }
        parsed = parsed * 10U + digit;
    }
    *frames = parsed;
    char resolution[8];
    char quality[4];
    const esp_err_t resolution_result =
        httpd_query_key_value(query, "resolution", resolution, sizeof(resolution));
    const esp_err_t quality_result =
        httpd_query_key_value(query, "quality", quality, sizeof(quality));
    if ((resolution_result != ESP_OK && resolution_result != ESP_ERR_NOT_FOUND) ||
        (quality_result != ESP_OK && quality_result != ESP_ERR_NOT_FOUND)) {
        return false;
    }
    return companion_s3_video_options_parse(resolution_result == ESP_OK ? resolution : NULL,
                                            quality_result == ESP_OK ? quality : NULL, options);
}

static const char *role_name(companion_role_t role) {
    switch (role) {
    case COMPANION_ROLE_TEMPORARY:
        return "temporary_visitor";
    case COMPANION_ROLE_MEMBER:
        return "authorized_member";
    case COMPANION_ROLE_ADMINISTRATOR:
        return "administrator";
    case COMPANION_ROLE_UNKNOWN:
    default:
        return "unknown_visitor";
    }
}

static esp_err_t send_result(httpd_req_t *http_request,
                             const companion_s3_lan_http_result_t *result) {
    char response[320];
    int length;
    esp_err_t status;

    if (http_request == NULL || result == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    length = snprintf(response, sizeof(response),
                      "{\"schemaVersion\":%u,\"requestId\":%lu,\"actorRole\":\"%s\","
                      "\"decision\":\"%s\",\"reason\":\"%s\",\"eventTimestampMs\":%lu,"
                      "\"intentQueued\":%s,\"u5DecisionPending\":%s}",
                      (unsigned int)COMPANION_S3_LAN_HTTP_SCHEMA_VERSION,
                      (unsigned long)result->audit.request_id, role_name(result->audit.actor_role),
                      result->accepted ? "accepted" : "rejected",
                      companion_s3_lan_http_reason_name(result->reason),
                      (unsigned long)result->audit.event_timestamp_ms,
                      result->accepted ? "true" : "false", result->accepted ? "true" : "false");
    if (length < 0 || (size_t)length >= sizeof(response)) {
        return ESP_ERR_INVALID_SIZE;
    }
    status = httpd_resp_set_status(http_request, companion_s3_lan_http_status_name(result->reason));
    if (status != ESP_OK) {
        return status;
    }
    status = httpd_resp_set_type(http_request, "application/json");
    if (status != ESP_OK) {
        return status;
    }
    status = httpd_resp_set_hdr(http_request, "Cache-Control", "no-store");
    if (status != ESP_OK) {
        return status;
    }
    return httpd_resp_send(http_request, response, length);
}

static const char *online_ai_reason_name(companion_s3_online_ai_runtime_reason_t reason) {
    switch (reason) {
    case COMPANION_S3_ONLINE_AI_RUNTIME_OK:
        return "OK";
    case COMPANION_S3_ONLINE_AI_RUNTIME_AUTH_REQUIRED:
        return "AUTH_REQUIRED";
    case COMPANION_S3_ONLINE_AI_RUNTIME_OFFLINE:
        return "OFFLINE";
    case COMPANION_S3_ONLINE_AI_RUNTIME_QUEUE_FULL:
        return "RESOURCE_BUSY";
    case COMPANION_S3_ONLINE_AI_RUNTIME_DUPLICATE_REQUEST:
        return "DUPLICATE_REQUEST";
    case COMPANION_S3_ONLINE_AI_RUNTIME_PROVIDER_REJECTED:
        return "PROVIDER_REJECTED";
    case COMPANION_S3_ONLINE_AI_RUNTIME_U5_REJECTED:
        return "U5_REJECTED";
    case COMPANION_S3_ONLINE_AI_RUNTIME_INVALID_INPUT:
    case COMPANION_S3_ONLINE_AI_RUNTIME_COUNT:
    default:
        return "INVALID_REQUEST";
    }
}

static esp_err_t send_chat_status(httpd_req_t *http_request, const char *status,
                                  uint32_t request_id, const char *state, const char *reason) {
    char response[192];
    int length;

    if (http_request == NULL || status == NULL || state == NULL || reason == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    length = snprintf(response, sizeof(response),
                      "{\"schemaVersion\":1,\"requestId\":%lu,\"state\":\"%s\","
                      "\"reason\":\"%s\"}",
                      (unsigned long)request_id, state, reason);
    if (length < 0 || (size_t)length >= sizeof(response) ||
        httpd_resp_set_status(http_request, status) != ESP_OK ||
        httpd_resp_set_type(http_request, "application/json") != ESP_OK ||
        httpd_resp_set_hdr(http_request, "Cache-Control", "no-store") != ESP_OK) {
        return ESP_FAIL;
    }
    return httpd_resp_send(http_request, response, length);
}

static esp_err_t send_chat_reply(httpd_req_t *http_request,
                                 const companion_s3_online_ai_runtime_reply_t *reply) {
    char prefix[256];
    char encoded[6];
    static const char HEX[] = "0123456789abcdef";
    int prefix_length;

    if (http_request == NULL || reply == NULL || !reply->valid ||
        reply->text_bytes > COMPANION_S3_ONLINE_AI_REPLY_BYTES_MAX ||
        reply->text[reply->text_bytes] != '\0') {
        return ESP_ERR_INVALID_ARG;
    }
    prefix_length = snprintf(prefix, sizeof(prefix),
                             "{\"schemaVersion\":1,\"requestId\":%lu,\"state\":\"COMPLETED\","
                             "\"reason\":\"%s\",\"u5IntentEmitted\":%s,\"text\":\"",
                             (unsigned long)reply->request_id, online_ai_reason_name(reply->reason),
                             reply->u5_intent_emitted ? "true" : "false");
    if (prefix_length < 0 || (size_t)prefix_length >= sizeof(prefix) ||
        httpd_resp_set_status(http_request, "200 OK") != ESP_OK ||
        httpd_resp_set_type(http_request, "application/json") != ESP_OK ||
        httpd_resp_set_hdr(http_request, "Cache-Control", "no-store") != ESP_OK ||
        httpd_resp_send_chunk(http_request, prefix, prefix_length) != ESP_OK) {
        return ESP_FAIL;
    }
    for (uint16_t index = 0U; index < reply->text_bytes; ++index) {
        const uint8_t value = (uint8_t)reply->text[index];
        const char *chunk = (const char *)&reply->text[index];
        size_t chunk_length = 1U;

        if (value == '"' || value == '\\') {
            encoded[0] = '\\';
            encoded[1] = (char)value;
            chunk = encoded;
            chunk_length = 2U;
        } else if (value < 0x20U) {
            encoded[0] = '\\';
            encoded[1] = 'u';
            encoded[2] = '0';
            encoded[3] = '0';
            encoded[4] = HEX[value >> 4U];
            encoded[5] = HEX[value & 0x0FU];
            chunk = encoded;
            chunk_length = sizeof(encoded);
        }
        if (httpd_resp_send_chunk(http_request, chunk, chunk_length) != ESP_OK) {
            return ESP_FAIL;
        }
    }
    if (httpd_resp_send_chunk(http_request, "\"}", 2) != ESP_OK) {
        return ESP_FAIL;
    }
    return httpd_resp_send_chunk(http_request, NULL, 0);
}

static esp_err_t pwa_asset_handler(httpd_req_t *http_request) {
    size_t length = 0U;
    const char *asset = NULL;
    const char *content_type = "text/plain; charset=utf-8";

    if (http_request == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (strcmp(http_request->uri, COMPANION_S3_LAN_HTTP_INDEX_URI) == 0) {
        asset = companion_s3_pwa_index_html(&length);
        content_type = "text/html; charset=utf-8";
    } else if (strcmp(http_request->uri, COMPANION_S3_LAN_HTTP_APP_URI) == 0) {
        asset = companion_s3_pwa_app_js(&length);
        content_type = "application/javascript; charset=utf-8";
    } else if (strcmp(http_request->uri, COMPANION_S3_LAN_HTTP_MANIFEST_URI) == 0) {
        asset = companion_s3_pwa_manifest(&length);
        content_type = "application/manifest+json";
    } else {
        return httpd_resp_send_err(http_request, HTTPD_404_NOT_FOUND, "NOT_FOUND");
    }
    if (httpd_resp_set_type(http_request, content_type) != ESP_OK ||
        httpd_resp_set_hdr(http_request, "Cache-Control", "no-store") != ESP_OK) {
        return ESP_FAIL;
    }
    return httpd_resp_send(http_request, asset, (ssize_t)length);
}

static companion_s3_lan_http_result_t rejected_result(uint32_t request_id, uint32_t now_ms,
                                                      companion_s3_lan_http_reason_t reason) {
    return (companion_s3_lan_http_result_t){
        .accepted = false,
        .reason = reason,
        .audit =
            {
                .request_id = request_id,
                .actor_role = COMPANION_ROLE_UNKNOWN,
                .decision = COMPANION_DECISION_REJECTED,
                .event_timestamp_ms = now_ms,
            },
    };
}

static companion_s3_lan_http_reason_t
espclaw_reason_for_lan(const companion_s3_espclaw_target_result_t *bridge_result) {
    if (bridge_result == NULL) {
        return COMPANION_S3_LAN_HTTP_INVALID_REQUEST;
    }
    if (bridge_result->agent.reason == COMPANION_S3_ESPCLAW_AGENT_SESSION_REQUIRED ||
        bridge_result->agent.reason == COMPANION_S3_ESPCLAW_AGENT_SESSION_MISMATCH) {
        return COMPANION_S3_LAN_HTTP_AUTH_REQUIRED;
    }
    if (bridge_result->agent.reason == COMPANION_S3_ESPCLAW_AGENT_HANDOFF_REJECTED) {
        return COMPANION_S3_LAN_HTTP_RESOURCE_BUSY;
    }
    return COMPANION_S3_LAN_HTTP_INVALID_REQUEST;
}

static companion_s3_lan_http_result_t
espclaw_lan_result(const companion_s3_lan_http_request_t *request, uint32_t now_ms,
                   const companion_s3_espclaw_target_result_t *bridge_result) {
    companion_s3_lan_http_result_t result = rejected_result(
        request == NULL ? 0U : request->request_id, now_ms, espclaw_reason_for_lan(bridge_result));

    if (request != NULL && bridge_result != NULL && bridge_result->accepted) {
        result.accepted = true;
        result.reason = COMPANION_S3_LAN_HTTP_OK;
        result.audit.actor_role = request->role;
        result.audit.decision = COMPANION_DECISION_ACCEPTED;
    }
    return result;
}

typedef enum {
    LAN_HTTP_LOCK_ERROR = 0,
    LAN_HTTP_LOCK_BUSY,
    LAN_HTTP_LOCK_ACQUIRED
} lan_http_lock_result_t;

static lan_http_lock_result_t runtime_try_lock(companion_s3_lan_http_runtime_t **runtime,
                                               QueueHandle_t *queue,
                                               SemaphoreHandle_t *runtime_mutex,
                                               bool allow_stopping);
static bool runtime_lock(companion_s3_lan_http_runtime_t **runtime, QueueHandle_t *queue,
                         SemaphoreHandle_t *runtime_mutex, bool allow_stopping);

static companion_s3_session_check_t session_lock_failure(lan_http_lock_result_t lock) {
    return lock == LAN_HTTP_LOCK_BUSY ? COMPANION_S3_SESSION_CHECK_BUSY
                                      : COMPANION_S3_SESSION_CHECK_UNAVAILABLE;
}

static bool wall_clock_unix_ms_locked(int64_t *unix_ms) {
    const time_t unix_seconds = time(NULL);
    if (unix_ms == NULL) {
        return false;
    }
    if (unix_seconds >= (time_t)COMPANION_S3_ALARM_MIN_UNIX_SECONDS) {
        *unix_ms = (int64_t)unix_seconds * 1000LL;
        return true;
    }
    if (server_context.clock_anchor_ready) {
        const uint64_t now_mono_ms = (uint64_t)esp_timer_get_time() / 1000ULL;
        const uint64_t delta_ms = now_mono_ms >= server_context.clock_anchor_mono_ms
                                      ? now_mono_ms - server_context.clock_anchor_mono_ms
                                      : 0ULL;
        *unix_ms = server_context.clock_anchor_unix_ms + (int64_t)delta_ms;
        return true;
    }
    return false;
}

static bool current_wall_clock_unix_ms(int64_t *unix_ms) {
    companion_s3_lan_http_runtime_t *runtime;
    QueueHandle_t queue;
    SemaphoreHandle_t mutex;
    const time_t unix_seconds = time(NULL);
    if (unix_ms == NULL) {
        return false;
    }
    if (unix_seconds >= (time_t)COMPANION_S3_ALARM_MIN_UNIX_SECONDS) {
        *unix_ms = (int64_t)unix_seconds * 1000LL;
        return true;
    }
    if (!runtime_lock(&runtime, &queue, &mutex, false)) {
        return false;
    }
    (void)runtime;
    (void)queue;
    const bool ready = wall_clock_unix_ms_locked(unix_ms);
    (void)release_runtime_and_state(mutex);
    return ready;
}

static bool session_is_current(const companion_s3_lan_http_runtime_t *runtime, uint32_t session_id,
                               uint32_t now_ms) {
    if (runtime == NULL || !runtime->policy.authenticated || session_id == 0U ||
        runtime->policy.session_id != session_id ||
        (uint32_t)(now_ms - runtime->policy.session_started_ms) >=
            COMPANION_S3_SESSION_MAX_AGE_MS) {
        return false;
    }
    if (server_context.session_member_id != 0U && !server_context.session_forever) {
        int64_t now_unix_ms = 0;
        if (!wall_clock_unix_ms_locked(&now_unix_ms) ||
            now_unix_ms >= server_context.session_expires_at_unix_ms) {
            return false;
        }
    }
    return true;
}

static bool session_has_permission_locked(const companion_s3_lan_http_runtime_t *runtime,
                                          uint32_t session_id, uint32_t now_ms,
                                          bool require_administrator, uint16_t required_perm,
                                          bool *authenticated) {
    if (authenticated != NULL) {
        *authenticated = false;
    }
    if (!session_is_current(runtime, session_id, now_ms)) {
        return false;
    }
    if (authenticated != NULL) {
        *authenticated = true;
    }
    if (runtime->policy.role == COMPANION_ROLE_ADMINISTRATOR) {
        return true;
    }
    if (require_administrator) {
        return false;
    }
    return runtime->policy.role == COMPANION_ROLE_MEMBER &&
           (server_context.session_permissions & required_perm) == required_perm;
}

companion_s3_session_check_t
companion_s3_lan_http_server_check_session(const companion_s3_session_grant_t *grant,
                                           bool require_administrator) {
    companion_s3_lan_http_runtime_t *runtime;
    QueueHandle_t queue;
    SemaphoreHandle_t mutex;

    if (grant == NULL || grant->session_id == 0U) {
        return COMPANION_S3_SESSION_CHECK_DENIED;
    }
    const lan_http_lock_result_t lock = runtime_try_lock(&runtime, &queue, &mutex, false);
    if (lock != LAN_HTTP_LOCK_ACQUIRED) {
        return session_lock_failure(lock);
    }
    const uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    const bool authorized = session_is_current(runtime, grant->session_id, now_ms) &&
                            runtime->policy.role == grant->role &&
                            runtime->policy.session_started_ms == grant->started_ms &&
                            (!require_administrator || grant->role == COMPANION_ROLE_ADMINISTRATOR);
    if (!release_runtime_and_state(mutex)) {
        return COMPANION_S3_SESSION_CHECK_UNAVAILABLE;
    }
    return authorized ? COMPANION_S3_SESSION_CHECK_CURRENT : COMPANION_S3_SESSION_CHECK_DENIED;
}

bool companion_s3_lan_http_server_authorize_session(const companion_s3_session_grant_t *grant,
                                                    bool require_administrator) {
    return companion_s3_lan_http_server_check_session(grant, require_administrator) ==
           COMPANION_S3_SESSION_CHECK_CURRENT;
}

static esp_err_t state_handler(httpd_req_t *http_request) {
    companion_s3_pwa_state_endpoint_t endpoint;
    companion_s3_lan_http_runtime_t *runtime;
    QueueHandle_t queue;
    SemaphoreHandle_t mutex;
    char response[COMPANION_S3_PWA_STATE_JSON_CAPACITY];
    uint32_t session_id;
    uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    companion_s3_pwa_state_result_t result;
    const char *uri;

    if (http_request == NULL || !parse_session_id(http_request, &session_id)) {
        return http_request == NULL
                   ? ESP_ERR_INVALID_ARG
                   : httpd_resp_send_err(http_request, HTTPD_401_UNAUTHORIZED, "AUTH_REQUIRED");
    }
    uri = http_request->uri;
    if (strcmp(uri, COMPANION_S3_LAN_HTTP_STATUS_URI) == 0) {
        endpoint = COMPANION_S3_PWA_STATE_STATUS;
    } else if (strcmp(uri, COMPANION_S3_LAN_HTTP_ENVIRONMENT_URI) == 0) {
        endpoint = COMPANION_S3_PWA_STATE_ENVIRONMENT;
    } else if (strcmp(uri, COMPANION_S3_LAN_HTTP_HOME_URI) == 0) {
        endpoint = COMPANION_S3_PWA_STATE_HOME;
    } else if (strcmp(uri, COMPANION_S3_LAN_HTTP_MOOD_WEEK_URI) == 0) {
        endpoint = COMPANION_S3_PWA_STATE_MOOD_WEEK;
    } else {
        return httpd_resp_send_err(http_request, HTTPD_404_NOT_FOUND, "NOT_FOUND");
    }
    if (!runtime_lock(&runtime, &queue, &mutex, false)) {
        return httpd_resp_send_err(http_request, HTTPD_500_INTERNAL_SERVER_ERROR, "RESOURCE_BUSY");
    }
    (void)queue;
    if (!session_is_current(runtime, session_id, now_ms)) {
        if (!give_runtime_mutex_or_quarantine(mutex) || !unlock_state_gate_or_quarantine()) {
            return ESP_FAIL;
        }
        return httpd_resp_send_err(http_request, HTTPD_401_UNAUTHORIZED, "AUTH_REQUIRED");
    }
    result = companion_s3_pwa_state_render(runtime, &server_context.pwa_facts, session_id, now_ms,
                                           endpoint, response, sizeof(response));
    if (!give_runtime_mutex_or_quarantine(mutex) || !unlock_state_gate_or_quarantine()) {
        return ESP_FAIL;
    }
    if (httpd_resp_set_type(http_request, "application/json") != ESP_OK ||
        httpd_resp_set_hdr(http_request, "Cache-Control", "no-store") != ESP_OK ||
        httpd_resp_set_status(http_request, companion_s3_pwa_state_http_status(result.reason)) !=
            ESP_OK) {
        return ESP_FAIL;
    }
    return httpd_resp_send(http_request, response, (ssize_t)result.json_length);
}

static bool receive_lan_body(httpd_req_t *http_request, char *body, size_t body_capacity,
                             size_t *received_bytes) {
    size_t received = 0U;

    if (http_request == NULL || body == NULL || received_bytes == NULL ||
        http_request->content_len == 0U || (size_t)http_request->content_len >= body_capacity) {
        return false;
    }
    while (received < (size_t)http_request->content_len) {
        int chunk = httpd_req_recv(http_request, &body[received],
                                   (size_t)http_request->content_len - received);
        if (chunk <= 0) {
            return false;
        }
        received += (size_t)chunk;
    }
    *received_bytes = received;
    return true;
}

static const char *session_role_name(companion_role_t role) {
    switch (role) {
    case COMPANION_ROLE_TEMPORARY:
        return "temporary_visitor";
    case COMPANION_ROLE_MEMBER:
        return "authorized_member";
    case COMPANION_ROLE_ADMINISTRATOR:
        return "administrator";
    case COMPANION_ROLE_UNKNOWN:
    default:
        return "unknown";
    }
}

static esp_err_t send_session_status(httpd_req_t *http_request, const char *status,
                                     const char *state, const char *reason,
                                     const companion_s3_session_grant_t *grant) {
    char response[256];
    int length;

    if (http_request == NULL || status == NULL || state == NULL || reason == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (grant == NULL) {
        length =
            snprintf(response, sizeof(response),
                     "{\"schemaVersion\":1,\"state\":\"%s\",\"reason\":\"%s\"}", state, reason);
    } else {
        length = snprintf(response, sizeof(response),
                          "{\"schemaVersion\":1,\"state\":\"%s\",\"reason\":\"%s\","
                          "\"role\":\"%s\",\"sessionId\":%lu,\"startedMs\":%lu,"
                          "\"temporaryPhotoGranted\":%s}",
                          state, reason, session_role_name(grant->role),
                          (unsigned long)grant->session_id, (unsigned long)grant->started_ms,
                          grant->temporary_photo_granted ? "true" : "false");
    }
    if (length < 0 || (size_t)length >= sizeof(response) ||
        httpd_resp_set_status(http_request, status) != ESP_OK ||
        httpd_resp_set_type(http_request, "application/json") != ESP_OK ||
        httpd_resp_set_hdr(http_request, "Cache-Control", "no-store") != ESP_OK) {
        return ESP_FAIL;
    }
    return httpd_resp_send(http_request, response, length);
}

static esp_err_t send_xiaozhi_status(httpd_req_t *http_request, const char *status,
                                     const char *state, const char *reason) {
    char response[128];
    int length;

    if (http_request == NULL || status == NULL || state == NULL || reason == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    length = snprintf(response, sizeof(response),
                      "{\"schemaVersion\":1,\"state\":\"%s\",\"reason\":\"%s\"}", state, reason);
    if (length < 0 || (size_t)length >= sizeof(response) ||
        httpd_resp_set_status(http_request, status) != ESP_OK ||
        httpd_resp_set_type(http_request, "application/json") != ESP_OK ||
        httpd_resp_set_hdr(http_request, "Cache-Control", "no-store") != ESP_OK) {
        return ESP_FAIL;
    }
    return httpd_resp_send(http_request, response, length);
}

static bool current_session_grant(const companion_s3_lan_http_runtime_t *runtime,
                                  uint32_t session_id, uint32_t now_ms, bool require_administrator,
                                  companion_s3_session_grant_t *grant);
static void clear_secret_buffer(void *buffer, size_t bytes);

static const char *
espclaw_official_wechat_login_state_name(companion_s3_espclaw_official_wechat_login_state_t state) {
    switch (state) {
    case COMPANION_S3_ESPCLAW_WECHAT_LOGIN_WAITING:
        return "WAITING";
    case COMPANION_S3_ESPCLAW_WECHAT_LOGIN_QUEUE_RESERVED:
        return "QUEUE_RESERVED";
    case COMPANION_S3_ESPCLAW_WECHAT_LOGIN_STORE_PENDING:
        return "STORE_PENDING";
    case COMPANION_S3_ESPCLAW_WECHAT_LOGIN_MARK_PENDING:
        return "MARK_PENDING";
    case COMPANION_S3_ESPCLAW_WECHAT_LOGIN_PERSISTED:
        return "PERSISTED";
    case COMPANION_S3_ESPCLAW_WECHAT_LOGIN_FAULT:
        return "FAULT";
    case COMPANION_S3_ESPCLAW_WECHAT_LOGIN_IDLE:
    default:
        return "IDLE";
    }
}

static bool parse_espclaw_official_wechat_start(httpd_req_t *http_request, char *account_id,
                                                size_t account_id_capacity, bool *force) {
    char body[COMPANION_S3_LAN_HTTP_ESPCLAW_QR_START_BODY_CAPACITY + 1U] = {0};
    size_t body_bytes = 0U;
    cJSON *root = NULL;
    const cJSON *account = NULL;
    const cJSON *force_value = NULL;
    bool parsed = false;

    if (http_request == NULL || account_id == NULL || account_id_capacity == 0U || force == NULL) {
        return false;
    }
    account_id[0] = '\0';
    *force = false;
    if (http_request->content_len == 0) {
        return true;
    }
    if ((size_t)http_request->content_len > COMPANION_S3_LAN_HTTP_ESPCLAW_QR_START_BODY_CAPACITY ||
        !receive_lan_body(http_request, body, sizeof(body), &body_bytes)) {
        return false;
    }
    root = cJSON_ParseWithLength(body, body_bytes);
    if (!cJSON_IsObject(root)) {
        goto cleanup;
    }
    account = cJSON_GetObjectItemCaseSensitive(root, "account_id");
    force_value = cJSON_GetObjectItemCaseSensitive(root, "force");
    if ((account != NULL && !cJSON_IsString(account)) ||
        (force_value != NULL && !cJSON_IsBool(force_value)) ||
        (account != NULL && strlcpy(account_id, cJSON_GetStringValue(account),
                                    account_id_capacity) >= account_id_capacity)) {
        goto cleanup;
    }
    *force = cJSON_IsTrue(force_value);
    parsed = true;

cleanup:
    cJSON_Delete(root);
    clear_secret_buffer(body, sizeof(body));
    return parsed;
}

static esp_err_t
send_espclaw_official_wechat_status(httpd_req_t *http_request,
                                    companion_s3_espclaw_official_wechat_login_target_t *target) {
    companion_s3_espclaw_official_wechat_public_status_t *status = NULL;
    char *response = NULL;
    cJSON *root = NULL;
    esp_err_t result;

    status = heap_caps_calloc(1U, sizeof(*status), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    response = heap_caps_calloc(1U, COMPANION_S3_LAN_HTTP_ESPCLAW_QR_RESPONSE_CAPACITY,
                                MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (status == NULL || response == NULL) {
        result = send_xiaozhi_status(http_request, "503 Service Unavailable", "REJECTED",
                                     "RESOURCE_BUSY");
        goto cleanup;
    }
    result = companion_s3_espclaw_official_wechat_login_target_get_status(target, status);
    if (result != ESP_OK) {
        result = send_xiaozhi_status(http_request, "503 Service Unavailable", "REJECTED",
                                     "ESPCLAW_WECHAT_STATUS_UNAVAILABLE");
        goto cleanup;
    }
    root = cJSON_CreateObject();
    if (root == NULL || cJSON_AddBoolToObject(root, "ok", true) == NULL ||
        cJSON_AddBoolToObject(root, "active", status->active) == NULL ||
        cJSON_AddBoolToObject(root, "configured", status->configured) == NULL ||
        cJSON_AddBoolToObject(root, "completed", status->completed) == NULL ||
        cJSON_AddBoolToObject(root, "persisted", status->persisted) == NULL ||
        cJSON_AddStringToObject(root, "session_key", status->session_key) == NULL ||
        cJSON_AddStringToObject(root, "status", status->status) == NULL ||
        cJSON_AddStringToObject(root, "message", status->message) == NULL ||
        cJSON_AddStringToObject(root, "qr_data_url", status->qr_data_url) == NULL ||
        cJSON_AddStringToObject(
            root, "persistence_state",
            espclaw_official_wechat_login_state_name(
                companion_s3_espclaw_official_wechat_login_state(&target->login))) == NULL ||
        !cJSON_PrintPreallocated(root, response,
                                 (int)COMPANION_S3_LAN_HTTP_ESPCLAW_QR_RESPONSE_CAPACITY, false) ||
        httpd_resp_set_status(http_request, "200 OK") != ESP_OK ||
        httpd_resp_set_type(http_request, "application/json") != ESP_OK ||
        httpd_resp_set_hdr(http_request, "Cache-Control", "no-store") != ESP_OK) {
        result = ESP_FAIL;
        goto cleanup;
    }
    result = httpd_resp_sendstr(http_request, response);

cleanup:
    cJSON_Delete(root);
    if (status != NULL) {
        clear_secret_buffer(status, sizeof(*status));
    }
    if (response != NULL) {
        clear_secret_buffer(response, COMPANION_S3_LAN_HTTP_ESPCLAW_QR_RESPONSE_CAPACITY);
    }
    heap_caps_free(response);
    heap_caps_free(status);
    return result;
}

static esp_err_t espclaw_wechat_qr_handler(httpd_req_t *http_request) {
    companion_s3_lan_http_runtime_t *runtime;
    QueueHandle_t queue;
    SemaphoreHandle_t runtime_mutex;
    companion_s3_session_grant_t administrator = {0};
    companion_s3_espclaw_official_wechat_login_target_t *target;
    uint32_t session_id;
    uint32_t now_ms;
    bool authorized;

    if (http_request == NULL || !parse_session_id(http_request, &session_id) ||
        !runtime_lock(&runtime, &queue, &runtime_mutex, false)) {
        return send_xiaozhi_status(http_request, "401 Unauthorized", "REJECTED", "AUTH_REQUIRED");
    }
    (void)queue;
    now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    authorized = current_session_grant(runtime, session_id, now_ms, true, &administrator);
    if (!release_runtime_and_state(runtime_mutex)) {
        return ESP_FAIL;
    }
    if (!authorized) {
        return send_xiaozhi_status(http_request, "401 Unauthorized", "REJECTED", "AUTH_REQUIRED");
    }
    target = server_context.espclaw_official_wechat_login_target;
    if (target == NULL) {
        return send_xiaozhi_status(http_request, "503 Service Unavailable", "REJECTED",
                                   "ESPCLAW_UNAVAILABLE");
    }
    if (http_request->method == HTTP_POST) {
        char account_id[COMPANION_S3_ESPCLAW_OFFICIAL_WECHAT_ACCOUNT_CAPACITY] = {0};
        bool force = false;

        if (!parse_espclaw_official_wechat_start(http_request, account_id, sizeof(account_id),
                                                 &force)) {
            return send_xiaozhi_status(http_request, "400 Bad Request", "REJECTED",
                                       "INVALID_REQUEST");
        }
        if (companion_s3_espclaw_official_wechat_login_target_start(
                target, &administrator, account_id[0] == '\0' ? NULL : account_id, force) !=
            ESP_OK) {
            return send_xiaozhi_status(http_request, "409 Conflict", "REJECTED", "QR_START_FAILED");
        }
    } else if (http_request->method == HTTP_DELETE) {
        if (companion_s3_espclaw_official_wechat_login_target_cancel(target) != ESP_OK) {
            return send_xiaozhi_status(http_request, "409 Conflict", "REJECTED",
                                       "QR_CANCEL_FAILED");
        }
    } else if (http_request->method != HTTP_GET) {
        return send_xiaozhi_status(http_request, "400 Bad Request", "REJECTED", "INVALID_REQUEST");
    }
    return send_espclaw_official_wechat_status(http_request, target);
}

static esp_err_t espclaw_wechat_config_handler(httpd_req_t *http_request) {
    char body[COMPANION_S3_ESPCLAW_WECHAT_REQUEST_CAPACITY + 1U];
    size_t body_bytes = 0U;
    companion_s3_espclaw_wechat_http_config_t parsed = {0};
    companion_s3_espclaw_wechat_target_config_t config;
    companion_s3_lan_http_runtime_t *runtime;
    QueueHandle_t queue;
    SemaphoreHandle_t runtime_mutex;
    companion_s3_session_grant_t administrator = {0};
    uint32_t session_id;
    uint32_t now_ms;
    bool authorized;
    companion_s3_espclaw_wechat_target_t *target;

    if (http_request == NULL || http_request->method != HTTP_POST ||
        !parse_session_id(http_request, &session_id) ||
        !receive_lan_body(http_request, body, sizeof(body), &body_bytes)) {
        return send_xiaozhi_status(http_request, "400 Bad Request", "REJECTED", "INVALID_REQUEST");
    }
    if (!runtime_lock(&runtime, &queue, &runtime_mutex, false)) {
        return send_xiaozhi_status(http_request, "503 Service Unavailable", "REJECTED",
                                   "RESOURCE_BUSY");
    }
    (void)queue;
    now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    authorized = current_session_grant(runtime, session_id, now_ms, true, &administrator);
    if (!release_runtime_and_state(runtime_mutex)) {
        return ESP_FAIL;
    }
    if (!authorized) {
        return send_xiaozhi_status(http_request, "401 Unauthorized", "REJECTED", "AUTH_REQUIRED");
    }
    if (!companion_s3_espclaw_wechat_http_parse_config((const uint8_t *)body, body_bytes,
                                                       &parsed) ||
        parsed.timeout_ms > COMPANION_S3_ESPCLAW_WECHAT_TIMEOUT_MS_MAX) {
        return send_xiaozhi_status(http_request, "400 Bad Request", "REJECTED", "INVALID_REQUEST");
    }
    config = (companion_s3_espclaw_wechat_target_config_t){
        .base_url = parsed.base_url,
        .bot_token = parsed.bot_token,
        .server_cert_pem = parsed.server_cert_pem,
        .timeout_ms = parsed.timeout_ms,
        .on_message = NULL,
        .context = NULL,
    };
    target = server_context.espclaw_wechat_target;
    if (target == NULL || !companion_s3_espclaw_wechat_target_configure(target, &config)) {
        return send_xiaozhi_status(http_request, "503 Service Unavailable", "REJECTED",
                                   "ESPCLAW_UNAVAILABLE");
    }
    (void)administrator;
    return send_xiaozhi_status(http_request, "202 Accepted", "CONFIGURED", "OK");
}

static bool current_session_grant(const companion_s3_lan_http_runtime_t *runtime,
                                  uint32_t session_id, uint32_t now_ms, bool require_administrator,
                                  companion_s3_session_grant_t *grant) {
    if (runtime == NULL || grant == NULL || !session_is_current(runtime, session_id, now_ms) ||
        (require_administrator && runtime->policy.role != COMPANION_ROLE_ADMINISTRATOR)) {
        return false;
    }
    *grant = (companion_s3_session_grant_t){
        .role = runtime->policy.role,
        .session_id = runtime->policy.session_id,
        .started_ms = runtime->policy.session_started_ms,
        .temporary_photo_granted = runtime->policy.temporary_photo_granted,
    };
    return true;
}

static companion_s3_session_check_t
cota_current_administrator(uint32_t session_id, companion_s3_session_grant_t *administrator) {
    companion_s3_lan_http_runtime_t *runtime;
    QueueHandle_t queue;
    SemaphoreHandle_t mutex;
    if (administrator == NULL || session_id == 0U) {
        return COMPANION_S3_SESSION_CHECK_DENIED;
    }
    const lan_http_lock_result_t lock = runtime_try_lock(&runtime, &queue, &mutex, false);
    if (lock != LAN_HTTP_LOCK_ACQUIRED) {
        return session_lock_failure(lock);
    }
    const bool authorized = current_session_grant(
        runtime, session_id, (uint32_t)(esp_timer_get_time() / 1000LL), true, administrator);
    if (!release_runtime_and_state(mutex)) {
        return COMPANION_S3_SESSION_CHECK_UNAVAILABLE;
    }
    return authorized ? COMPANION_S3_SESSION_CHECK_CURRENT : COMPANION_S3_SESSION_CHECK_DENIED;
}

static bool cota_session_current(uint32_t session_id) {
    companion_s3_session_grant_t administrator;
    return cota_current_administrator(session_id, &administrator) ==
           COMPANION_S3_SESSION_CHECK_CURRENT;
}

static bool cota_uint_header(httpd_req_t *request, const char *name, uint32_t *value) {
    char text[11];
    const size_t length = httpd_req_get_hdr_value_len(request, name);
    if (length == 0U || length >= sizeof(text) ||
        httpd_req_get_hdr_value_str(request, name, text, sizeof(text)) != ESP_OK) {
        return false;
    }
    uint32_t parsed = 0U;
    for (size_t i = 0U; i < length; ++i) {
        if (text[i] < '0' || text[i] > '9') {
            return false;
        }
        const uint32_t digit = (uint32_t)(text[i] - '0');
        if (parsed > (UINT32_MAX - digit) / 10U) {
            return false;
        }
        parsed = parsed * 10U + digit;
    }
    *value = parsed;
    return true;
}

static esp_err_t cota_http_response(httpd_req_t *request, const char *http_status,
                                    const char *state, const char *reason,
                                    const companion_cota_file_status_t *status,
                                    uint32_t package_bytes, bool close_connection) {
    char body[384];
    const int length = snprintf(
        body, sizeof(body),
        "{\"schemaVersion\":1,\"state\":\"%s\",\"reason\":\"%s\","
        "\"receivedBytes\":%lu,\"checkedBytes\":%lu,\"packageBytes\":%lu,"
        "\"maxChunkBytes\":%u,\"signatureVerified\":false,\"installAvailable\":false}",
        state, reason, (unsigned long)status->received_bytes, (unsigned long)status->checked_bytes,
        (unsigned long)package_bytes, (unsigned)COMPANION_COTA_UPLOAD_CHUNK_BYTES);
    if (length < 0 || (size_t)length >= sizeof(body) ||
        httpd_resp_set_status(request, http_status) != ESP_OK ||
        httpd_resp_set_type(request, "application/json") != ESP_OK ||
        httpd_resp_set_hdr(request, "Cache-Control", "no-store") != ESP_OK ||
        (close_connection && httpd_resp_set_hdr(request, "Connection", "close") != ESP_OK)) {
        return ESP_FAIL;
    }
    const esp_err_t sent = httpd_resp_send(request, body, length);
    /* Rejected/partial request bodies must not become a second keepalive request. */
    return close_connection ? ESP_FAIL : sent;
}

static esp_err_t cota_package_handler(httpd_req_t *request) {
    companion_cota_file_status_t status = {0};
    uint32_t session_id = 0U, package_bytes = 0U, offset = 0U;
    char digest[65];
    companion_cota_file_id_t id;
    if (!parse_session_id(request, &session_id) || !cota_session_current(session_id)) {
        return cota_http_response(request, "401 Unauthorized", "REJECTED", "AUTH_REQUIRED", &status,
                                  0U, true);
    }
    if (!cota_uint_header(request, "X-Cota-Size", &package_bytes) ||
        httpd_req_get_hdr_value_len(request, "X-Cota-Sha256") != 64U ||
        httpd_req_get_hdr_value_str(request, "X-Cota-Sha256", digest, sizeof(digest)) != ESP_OK ||
        !companion_cota_file_id_parse(digest, package_bytes, &id) ||
        (request->method == HTTP_PUT &&
         (!cota_uint_header(request, "X-Cota-Offset", &offset) || request->content_len == 0U ||
          request->content_len > sizeof(cota_upload_buffer))) ||
        (request->method != HTTP_PUT && request->content_len != 0U)) {
        return cota_http_response(request, "400 Bad Request", "REJECTED", "INVALID_REQUEST",
                                  &status, 0U, true);
    }
    bool expected = false;
    if (server_context.cota_store == NULL ||
        !atomic_compare_exchange_strong(&server_context.cota_upload_busy, &expected, true)) {
        return cota_http_response(request, "503 Service Unavailable", "REJECTED", "UNAVAILABLE",
                                  &status, package_bytes, true);
    }
    companion_cota_file_result_t result = COMPANION_COTA_FILE_INVALID;
    if (request->method == HTTP_PUT) {
        size_t received = 0U;
        const int64_t started = esp_timer_get_time();
        while (received < request->content_len) {
            const size_t remaining = request->content_len - received;
            const int count =
                httpd_req_recv(request, (char *)cota_upload_buffer + received, remaining);
            if (count <= 0 || (size_t)count > remaining ||
                esp_timer_get_time() - started > 5000000LL || !cota_session_current(session_id)) {
                atomic_store(&server_context.cota_upload_busy, false);
                return cota_http_response(request, "408 Request Timeout", "REJECTED",
                                          "UPLOAD_INTERRUPTED", &status, package_bytes, true);
            }
            received += (size_t)count;
        }
        result = companion_cota_file_write(server_context.cota_store, &id, offset,
                                           cota_upload_buffer, received, &status);
    } else if (request->method == HTTP_GET) {
        result = companion_cota_file_status(server_context.cota_store, &id, &status);
    } else if (request->method == HTTP_POST) {
        result = companion_cota_file_finish(server_context.cota_store, &id, &status);
    } else if (request->method == HTTP_DELETE) {
        result = companion_cota_file_discard(server_context.cota_store, &id);
        if (result == COMPANION_COTA_FILE_OK) {
            result = companion_cota_file_status(server_context.cota_store, &id, &status);
        }
    }
    atomic_store(&server_context.cota_upload_busy, false);
    if (result != COMPANION_COTA_FILE_OK) {
        const char *reason = "STORAGE_UNAVAILABLE";
        const char *http_status = "503 Service Unavailable";
        if (result == COMPANION_COTA_FILE_INVALID) {
            reason = "INVALID_REQUEST";
            http_status = "400 Bad Request";
        } else if (result == COMPANION_COTA_FILE_CONFLICT) {
            reason = "OFFSET_OR_PACKAGE_CONFLICT";
            http_status = "409 Conflict";
        } else if (result == COMPANION_COTA_FILE_HASH_MISMATCH) {
            reason = "PACKAGE_HASH_MISMATCH";
            http_status = "422 Unprocessable Entity";
        } else if (result == COMPANION_COTA_FILE_BUSY) {
            reason = "RESOURCE_BUSY";
            http_status = "409 Conflict";
        }
        return cota_http_response(request, http_status, "REJECTED", reason, &status, package_bytes,
                                  true);
    }
    const char *state =
        status.received
            ? "RECEIVED"
            : (status.checking ? "CHECKING" : (status.received_bytes > 0U ? "UPLOADING" : "EMPTY"));
    return cota_http_response(request, status.checking ? "202 Accepted" : "200 OK", state, "OK",
                              &status, package_bytes, false);
}

static esp_err_t cota_request_handler(httpd_req_t *request, bool installing) {
    companion_cota_file_status_t status = {0};
    companion_s3_session_grant_t administrator = {0};
    companion_cota_file_id_t id;
    uint32_t session_id = 0U, package_bytes = 0U;
    char digest[65];
    const companion_s3_session_check_t authorization =
        parse_session_id(request, &session_id)
            ? cota_current_administrator(session_id, &administrator)
            : COMPANION_S3_SESSION_CHECK_DENIED;
    if (authorization == COMPANION_S3_SESSION_CHECK_DENIED) {
        return cota_http_response(request, "401 Unauthorized", "REJECTED", "AUTH_REQUIRED", &status,
                                  0U, true);
    }
    if (authorization != COMPANION_S3_SESSION_CHECK_CURRENT) {
        return cota_http_response(
            request, "503 Service Unavailable", "REJECTED",
            authorization == COMPANION_S3_SESSION_CHECK_BUSY ? "AUTHORIZATION_BUSY" : "UNAVAILABLE",
            &status, 0U, true);
    }
    if (request->method != HTTP_POST || request->content_len != 0U ||
        !cota_uint_header(request, "X-Cota-Size", &package_bytes) ||
        httpd_req_get_hdr_value_len(request, "X-Cota-Sha256") != 64U ||
        httpd_req_get_hdr_value_str(request, "X-Cota-Sha256", digest, sizeof(digest)) != ESP_OK ||
        !companion_cota_file_id_parse(digest, package_bytes, &id)) {
        return cota_http_response(request, "400 Bad Request", "REJECTED", "INVALID_REQUEST",
                                  &status, 0U, true);
    }
    const companion_s3_lan_cota_select_fn submit =
        installing ? server_context.cota_install : server_context.cota_select;
    void *const context =
        installing ? server_context.cota_install_context : server_context.cota_select_context;
    if (submit == NULL) {
        return cota_http_response(request, "503 Service Unavailable", "REJECTED", "UNAVAILABLE",
                                  &status, package_bytes, true);
    }
    bool expected = false;
    if (server_context.cota_store == NULL ||
        !atomic_compare_exchange_strong(&server_context.cota_upload_busy, &expected, true)) {
        return cota_http_response(request, "409 Conflict", "REJECTED", "STORAGE_BUSY", &status,
                                  package_bytes, true);
    }
    const companion_cota_file_result_t file_result =
        companion_cota_file_status(server_context.cota_store, &id, &status);
    atomic_store(&server_context.cota_upload_busy, false);
    if (file_result != COMPANION_COTA_FILE_OK || !status.received) {
        return cota_http_response(request, "409 Conflict", "REJECTED", "PACKAGE_NOT_COMPLETE",
                                  &status, package_bytes, true);
    }
    if (!submit(context, &administrator, id.sha256, id.bytes)) {
        return cota_http_response(request, "409 Conflict", "REJECTED",
                                  installing ? "INSTALL_UNAVAILABLE_OR_BUSY" : "SELECTION_BUSY",
                                  &status, package_bytes, true);
    }
    return cota_http_response(request, "202 Accepted", "QUEUED", "OK", &status, package_bytes,
                              false);
}

static esp_err_t cota_select_handler(httpd_req_t *request) {
    return cota_request_handler(request, false);
}

static esp_err_t cota_install_handler(httpd_req_t *request) {
    return cota_request_handler(request, true);
}

static esp_err_t cota_trust_handler(httpd_req_t *request) {
    companion_cota_file_status_t status = {0};
    companion_s3_session_grant_t administrator = {0};
    uint8_t capsule[COMPANION_S3_LAN_COTA_TRUST_CAPSULE_BYTES];
    uint32_t session_id = 0U;
    if (!parse_session_id(request, &session_id) ||
        cota_current_administrator(session_id, &administrator) !=
            COMPANION_S3_SESSION_CHECK_CURRENT) {
        return cota_http_response(request, "401 Unauthorized", "REJECTED", "AUTH_REQUIRED", &status,
                                  0U, true);
    }
    if (request->method != HTTP_POST || request->content_len == 0U ||
        request->content_len > sizeof(capsule)) {
        return cota_http_response(request, "400 Bad Request", "REJECTED", "INVALID_REQUEST",
                                  &status, 0U, true);
    }
    if (server_context.cota_trust == NULL) {
        return cota_http_response(request, "503 Service Unavailable", "REJECTED", "UNAVAILABLE",
                                  &status, 0U, true);
    }
    size_t received = 0U;
    const int64_t started = esp_timer_get_time();
    while (received < request->content_len) {
        const size_t remaining = request->content_len - received;
        const int count = httpd_req_recv(request, (char *)capsule + received, remaining);
        if (count <= 0 || (size_t)count > remaining || esp_timer_get_time() - started > 5000000LL ||
            !companion_s3_lan_http_server_authorize_session(&administrator, true)) {
            return cota_http_response(request, "408 Request Timeout", "REJECTED",
                                      "REQUEST_INTERRUPTED", &status, 0U, true);
        }
        received += (size_t)count;
    }
    if (!companion_s3_lan_http_server_authorize_session(&administrator, true) ||
        !server_context.cota_trust(server_context.cota_trust_context, &administrator, capsule,
                                   received)) {
        return cota_http_response(request, "409 Conflict", "REJECTED", "TRUST_UNAVAILABLE_OR_BUSY",
                                  &status, 0U, true);
    }
    return cota_http_response(request, "202 Accepted", "QUEUED", "TRUST_REQUEST_QUEUED", &status,
                              0U, false);
}

static companion_s3_face_model_id_t face_model_from_uri(const char *uri) {
    if (uri == NULL) {
        return COMPANION_S3_FACE_MODEL_INVALID;
    }
    if (strcmp(uri, COMPANION_S3_LAN_HTTP_FACE_MODEL_DETECTOR_URI) == 0) {
        return COMPANION_S3_FACE_MODEL_DETECTOR;
    }
    if (strcmp(uri, COMPANION_S3_LAN_HTTP_FACE_MODEL_FEATURE_URI) == 0) {
        return COMPANION_S3_FACE_MODEL_FEATURE;
    }
    if (strcmp(uri, COMPANION_S3_LAN_HTTP_FACE_MODEL_MSR_URI) == 0) {
        return COMPANION_S3_FACE_MODEL_LANDMARK_MSR;
    }
    if (strcmp(uri, COMPANION_S3_LAN_HTTP_FACE_MODEL_MNP_URI) == 0) {
        return COMPANION_S3_FACE_MODEL_LANDMARK_MNP;
    }
    return COMPANION_S3_FACE_MODEL_INVALID;
}

static esp_err_t send_face_model_status(httpd_req_t *http_request, const char *status,
                                        const char *state, const char *reason) {
    char response[128];
    int length;

    if (http_request == NULL || status == NULL || state == NULL || reason == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    length = snprintf(response, sizeof(response),
                      "{\"schemaVersion\":1,\"state\":\"%s\",\"reason\":\"%s\"}", state, reason);
    if (length < 0 || (size_t)length >= sizeof(response) ||
        httpd_resp_set_status(http_request, status) != ESP_OK ||
        httpd_resp_set_type(http_request, "application/json") != ESP_OK ||
        httpd_resp_set_hdr(http_request, "Cache-Control", "no-store") != ESP_OK) {
        return ESP_FAIL;
    }
    return httpd_resp_send(http_request, response, length);
}

static esp_err_t face_model_deployment_handler(httpd_req_t *http_request) {
    companion_s3_lan_http_runtime_t *runtime;
    QueueHandle_t queue;
    SemaphoreHandle_t runtime_mutex;
    companion_s3_session_grant_t administrator = {0};
    companion_s3_face_model_deployment_t *deployment;
    companion_s3_face_model_id_t model;
    companion_s3_face_model_deployment_result_t deployment_result;
    uint8_t chunk[COMPANION_S3_LAN_HTTP_FACE_MODEL_CHUNK_BYTES];
    uint32_t session_id;
    uint32_t now_ms;
    size_t received = 0U;
    bool authorized;

    if (http_request == NULL || http_request->method != HTTP_POST ||
        !parse_session_id(http_request, &session_id) ||
        !runtime_lock(&runtime, &queue, &runtime_mutex, false)) {
        return send_face_model_status(http_request, "401 Unauthorized", "REJECTED",
                                      "AUTH_REQUIRED");
    }
    (void)queue;
    now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    authorized = current_session_grant(runtime, session_id, now_ms, true, &administrator);
    if (!release_runtime_and_state(runtime_mutex)) {
        return ESP_FAIL;
    }
    if (!authorized) {
        return send_face_model_status(http_request, "401 Unauthorized", "REJECTED",
                                      "AUTH_REQUIRED");
    }
    model = face_model_from_uri(http_request->uri);
    deployment = server_context.face_model_deployment;
    if (model == COMPANION_S3_FACE_MODEL_INVALID || deployment == NULL ||
        http_request->content_len <= 0) {
        return send_face_model_status(http_request, "400 Bad Request", "REJECTED",
                                      "INVALID_REQUEST");
    }
    {
        bool expected = false;
        if (!atomic_compare_exchange_strong(&server_context.resource_upload_busy, &expected,
                                            true)) {
            return send_face_model_status(http_request, "503 Service Unavailable", "REJECTED",
                                          "RESOURCE_BUSY");
        }
    }
    deployment_result = companion_s3_face_model_deployment_begin(
        deployment, model, (uint32_t)http_request->content_len);
    if (deployment_result != COMPANION_S3_FACE_MODEL_DEPLOYMENT_OK) {
        atomic_store(&server_context.resource_upload_busy, false);
        return send_face_model_status(
            http_request,
            deployment_result == COMPANION_S3_FACE_MODEL_DEPLOYMENT_LENGTH_REJECTED
                ? "400 Bad Request"
                : "503 Service Unavailable",
            "REJECTED",
            deployment_result == COMPANION_S3_FACE_MODEL_DEPLOYMENT_LENGTH_REJECTED
                ? "MODEL_LENGTH_REJECTED"
                : "STORAGE_UNAVAILABLE");
    }
    while (received < (size_t)http_request->content_len) {
        const size_t remaining = (size_t)http_request->content_len - received;
        const size_t requested = remaining < sizeof(chunk) ? remaining : sizeof(chunk);
        const int bytes = httpd_req_recv(http_request, (char *)chunk, requested);

        if (bytes <= 0 || (size_t)bytes > requested ||
            companion_s3_face_model_deployment_write(deployment, chunk, (size_t)bytes) !=
                COMPANION_S3_FACE_MODEL_DEPLOYMENT_OK) {
            companion_s3_face_model_deployment_abort(deployment);
            atomic_store(&server_context.resource_upload_busy, false);
            return send_face_model_status(http_request, "503 Service Unavailable", "REJECTED",
                                          "STORAGE_UNAVAILABLE");
        }
        received += (size_t)bytes;
    }
    deployment_result = companion_s3_face_model_deployment_commit(deployment);
    atomic_store(&server_context.resource_upload_busy, false);
    if (deployment_result != COMPANION_S3_FACE_MODEL_DEPLOYMENT_OK) {
        return send_face_model_status(http_request, "503 Service Unavailable", "REJECTED",
                                      "MODEL_HASH_REJECTED");
    }
    return send_face_model_status(http_request, "201 Created", "DEPLOYED", "OK");
}

static companion_s3_session_check_t
resource_upload_check_session(const companion_s3_session_grant_t *administrator) {
    for (unsigned attempt = 0U; attempt < 10U; ++attempt) {
        const companion_s3_session_check_t check =
            companion_s3_lan_http_server_check_session(administrator, true);
        if (check != COMPANION_S3_SESSION_CHECK_BUSY) {
            return check;
        }
        vTaskDelay(1U);
    }
    return COMPANION_S3_SESSION_CHECK_BUSY;
}

static esp_err_t tts_asset_deployment_handler(httpd_req_t *http_request) {
    companion_s3_session_grant_t administrator = {0};
    companion_s3_storage_target_adapter_t *storage = server_context.tts_storage;
    companion_s3_storage_result_t result;
    uint32_t session_id;
    uint8_t chunk[COMPANION_S3_LAN_HTTP_FACE_MODEL_CHUNK_BYTES];
    uint8_t digest[COMPANION_S3_STORAGE_SHA256_BYTES];
    mbedtls_sha256_context sha;
    size_t received = 0U;
    const char *status = "503 Service Unavailable";
    const char *reason = "STORAGE_UNAVAILABLE";
    bool expected = false;
    bool pending = false;
    bool deployed = false;
    companion_s3_session_check_t session_check;

    if (http_request == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!parse_session_id(http_request, &session_id) ||
        cota_current_administrator(session_id, &administrator) !=
            COMPANION_S3_SESSION_CHECK_CURRENT) {
        return send_face_model_status(http_request, "401 Unauthorized", "REJECTED",
                                      "AUTH_REQUIRED");
    }
    if (http_request->method != HTTP_POST ||
        http_request->content_len != COMPANION_S3_OFFLINE_TTS_ASSET_BYTES) {
        return send_face_model_status(http_request, "400 Bad Request", "REJECTED",
                                      "ASSET_LENGTH_REJECTED");
    }
    if (storage == NULL ||
        !atomic_compare_exchange_strong(&server_context.resource_upload_busy, &expected, true)) {
        return send_face_model_status(http_request, "503 Service Unavailable", "REJECTED",
                                      "RESOURCE_BUSY");
    }
    mbedtls_sha256_init(&sha);
    if (mbedtls_sha256_starts(&sha, 0) != 0) {
        goto cleanup;
    }
    result = companion_s3_storage_target_adapter_begin(storage, COMPANION_S3_OFFLINE_TTS_ASSET_PATH,
                                                       sizeof(COMPANION_S3_OFFLINE_TTS_ASSET_PATH),
                                                       &k_offline_tts_manifest);
    if (!result.accepted) {
        goto cleanup;
    }
    pending = true;
    while (received < COMPANION_S3_OFFLINE_TTS_ASSET_BYTES) {
        const size_t remaining = COMPANION_S3_OFFLINE_TTS_ASSET_BYTES - received;
        const size_t requested = remaining < sizeof(chunk) ? remaining : sizeof(chunk);
        const int bytes = httpd_req_recv(http_request, (char *)chunk, requested);

        session_check = resource_upload_check_session(&administrator);
        if (session_check != COMPANION_S3_SESSION_CHECK_CURRENT) {
            goto authorization_failed;
        }
        if (bytes <= 0 || (size_t)bytes > requested) {
            status = "400 Bad Request";
            reason = "UPLOAD_INTERRUPTED";
            goto cleanup;
        }
        if (mbedtls_sha256_update(&sha, chunk, (size_t)bytes) != 0) {
            goto cleanup;
        }
        result = companion_s3_storage_target_adapter_write(storage, chunk, (size_t)bytes);
        if (!result.accepted) {
            goto cleanup;
        }
        received += (size_t)bytes;
    }
    if (mbedtls_sha256_finish(&sha, digest) != 0) {
        goto cleanup;
    }
    if (memcmp(digest, k_offline_tts_manifest.sha256, sizeof(digest)) != 0) {
        status = "400 Bad Request";
        reason = "ASSET_HASH_REJECTED";
        goto cleanup;
    }
    session_check = resource_upload_check_session(&administrator);
    if (session_check != COMPANION_S3_SESSION_CHECK_CURRENT) {
        goto authorization_failed;
    }
    result = companion_s3_storage_target_adapter_commit(storage);
    if (result.accepted) {
        pending = false;
        deployed = true;
        status = "201 Created";
        reason = "OK";
        ESP_LOGI(TAG, "offline TTS asset committed bytes=%u",
                 (unsigned)COMPANION_S3_OFFLINE_TTS_ASSET_BYTES);
    }
    goto cleanup;
authorization_failed:
    if (session_check == COMPANION_S3_SESSION_CHECK_DENIED) {
        status = "401 Unauthorized";
        reason = "AUTH_REQUIRED";
    } else {
        reason = "SESSION_UNAVAILABLE";
    }
cleanup:
    if (pending && !companion_s3_storage_target_adapter_abort(storage).accepted) {
        status = "503 Service Unavailable";
        reason = "STORAGE_RECOVERY_REQUIRED";
    }
    if (companion_s3_storage_is_degraded(storage->storage)) {
        status = "503 Service Unavailable";
        reason = "STORAGE_RECOVERY_REQUIRED";
    }
    mbedtls_sha256_free(&sha);
    atomic_store(&server_context.resource_upload_busy, false);
    return send_face_model_status(http_request, status, deployed ? "DEPLOYED" : "REJECTED", reason);
}

static esp_err_t xiaozhi_config_handler(httpd_req_t *http_request) {
    char body[COMPANION_S3_XIAOZHI_HTTP_BODY_CAPACITY + 1U];
    size_t body_bytes = 0U;
    uint32_t session_id;
    uint32_t now_ms;
    companion_s3_xiaozhi_http_config_request_t parsed = {0};
    companion_s3_xiaozhi_session_config_t config;
    companion_s3_session_grant_t administrator = {0};
    companion_s3_lan_http_runtime_t *runtime;
    QueueHandle_t queue;
    SemaphoreHandle_t runtime_mutex;
    companion_s3_xiaozhi_interaction_owner_t *owner;
    bool authorized;

    if (http_request == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    if (!parse_session_id(http_request, &session_id) &&
        !establish_bootstrap_session(http_request, now_ms, &session_id)) {
        return send_xiaozhi_status(http_request, "401 Unauthorized", "REJECTED", "AUTH_REQUIRED");
    }
    if (!receive_lan_body(http_request, body, sizeof(body), &body_bytes)) {
        return send_xiaozhi_status(http_request, "400 Bad Request", "REJECTED", "INVALID_REQUEST");
    }
    const bool revoke = http_request->method == HTTP_DELETE;
    if ((revoke && !companion_s3_xiaozhi_http_parse_revoke((const uint8_t *)body, body_bytes)) ||
        (!revoke &&
         !companion_s3_xiaozhi_http_parse_config((const uint8_t *)body, body_bytes, &parsed))) {
        return send_xiaozhi_status(http_request, "400 Bad Request", "REJECTED", "INVALID_REQUEST");
    }
    if (!runtime_lock(&runtime, &queue, &runtime_mutex, false)) {
        return send_xiaozhi_status(http_request, "503 Service Unavailable", "REJECTED",
                                   "RESOURCE_BUSY");
    }
    (void)queue;
    now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    authorized = current_session_grant(runtime, session_id, now_ms, true, &administrator);
    if (!release_runtime_and_state(runtime_mutex)) {
        return ESP_FAIL;
    }
    if (!authorized) {
        return send_xiaozhi_status(http_request, "401 Unauthorized", "REJECTED", "AUTH_REQUIRED");
    }
    owner = server_context.xiaozhi_interaction_owner;
    if (revoke) {
        if (owner == NULL || !companion_s3_xiaozhi_interaction_owner_request_revoke(owner)) {
            return send_xiaozhi_status(http_request, "503 Service Unavailable", "REJECTED",
                                       "RESOURCE_BUSY");
        }
        return send_xiaozhi_status(http_request, "202 Accepted", "QUEUED", "OK");
    }
    config = (companion_s3_xiaozhi_session_config_t){
        .endpoint_url = parsed.endpoint_url,
        .bearer_token = parsed.bearer_token,
        .device_id = parsed.device_id,
        .client_id = parsed.client_id,
        .connect_timeout_ms = parsed.connect_timeout_ms,
    };
    if (owner == NULL ||
        !companion_s3_xiaozhi_interaction_owner_provision(owner, &administrator, &config)) {
        return send_xiaozhi_status(http_request, "503 Service Unavailable", "REJECTED",
                                   "RESOURCE_BUSY");
    }
    return send_xiaozhi_status(http_request, "202 Accepted", "QUEUED", "OK");
}

static esp_err_t xiaozhi_interaction_handler(httpd_req_t *http_request) {
    char body[COMPANION_S3_XIAOZHI_HTTP_BODY_CAPACITY + 1U];
    size_t body_bytes = 0U;
    uint32_t session_id;
    uint32_t now_ms;
    companion_s3_xiaozhi_http_action_t action;
    companion_s3_session_grant_t interaction = {0};
    companion_s3_lan_http_runtime_t *runtime;
    QueueHandle_t queue;
    SemaphoreHandle_t runtime_mutex;
    companion_s3_xiaozhi_interaction_owner_t *owner;
    bool authorized;
    bool queued;

    if (http_request == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!parse_session_id(http_request, &session_id)) {
        return send_xiaozhi_status(http_request, "401 Unauthorized", "REJECTED", "AUTH_REQUIRED");
    }
    if (!receive_lan_body(http_request, body, sizeof(body), &body_bytes) ||
        !companion_s3_xiaozhi_http_parse_action((const uint8_t *)body, body_bytes, &action)) {
        return send_xiaozhi_status(http_request, "400 Bad Request", "REJECTED", "INVALID_REQUEST");
    }
    if (!runtime_lock(&runtime, &queue, &runtime_mutex, false)) {
        return send_xiaozhi_status(http_request, "503 Service Unavailable", "REJECTED",
                                   "RESOURCE_BUSY");
    }
    (void)queue;
    now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    authorized = current_session_grant(runtime, session_id, now_ms, false, &interaction) &&
                 (interaction.role == COMPANION_ROLE_MEMBER ||
                  interaction.role == COMPANION_ROLE_ADMINISTRATOR);
    if (!release_runtime_and_state(runtime_mutex)) {
        return ESP_FAIL;
    }
    if (!authorized) {
        return send_xiaozhi_status(http_request, "401 Unauthorized", "REJECTED", "AUTH_REQUIRED");
    }
    owner = server_context.xiaozhi_interaction_owner;
    if (owner == NULL) {
        return send_xiaozhi_status(http_request, "503 Service Unavailable", "REJECTED",
                                   "XIAOZHI_UNAVAILABLE");
    }
    queued = action == COMPANION_S3_XIAOZHI_HTTP_ACTION_START
                 ? companion_s3_xiaozhi_interaction_owner_request_start(owner, &interaction)
                 : companion_s3_xiaozhi_interaction_owner_request_stop(owner, &interaction);
    if (!queued) {
        return send_xiaozhi_status(http_request, "503 Service Unavailable", "REJECTED",
                                   "RESOURCE_BUSY");
    }
    return send_xiaozhi_status(http_request, "202 Accepted", "QUEUED", "OK");
}

static esp_err_t online_ai_config_handler(httpd_req_t *http_request) {
    char body[COMPANION_S3_ONLINE_AI_HTTP_BODY_CAPACITY + 1U];
    size_t body_bytes = 0U;
    uint32_t session_id;
    uint32_t now_ms;
    companion_s3_session_grant_t administrator = {0};
    companion_s3_lan_http_runtime_t *runtime;
    QueueHandle_t queue;
    SemaphoreHandle_t runtime_mutex;
    companion_s3_online_ai_provisioning_owner_t *owner;
    bool authorized;
    bool queued;

    if (http_request == NULL ||
        (!parse_session_id(http_request, &session_id) &&
         !establish_bootstrap_session(http_request, (uint32_t)(esp_timer_get_time() / 1000LL),
                                      &session_id)) ||
        !runtime_lock(&runtime, &queue, &runtime_mutex, false)) {
        return send_xiaozhi_status(http_request, "401 Unauthorized", "REJECTED", "AUTH_REQUIRED");
    }
    (void)queue;
    now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    authorized = current_session_grant(runtime, session_id, now_ms, true, &administrator);
    if (!release_runtime_and_state(runtime_mutex)) {
        return ESP_FAIL;
    }
    if (!authorized) {
        return send_xiaozhi_status(http_request, "401 Unauthorized", "REJECTED", "AUTH_REQUIRED");
    }
    owner = server_context.online_ai_provisioning_owner;
    if (owner == NULL) {
        return send_xiaozhi_status(http_request, "503 Service Unavailable", "REJECTED",
                                   "ONLINE_AI_UNAVAILABLE");
    }
    if (http_request->method == HTTP_DELETE) {
        queued = companion_s3_online_ai_provisioning_owner_queue_revoke(owner, &administrator);
    } else if (http_request->method == HTTP_POST &&
               receive_lan_body(http_request, body, sizeof(body), &body_bytes)) {
        companion_s3_online_ai_http_config_request_t parsed = {0};
        companion_s3_online_ai_target_config_t config;

        queued =
            companion_s3_online_ai_http_parse_config((const uint8_t *)body, body_bytes, &parsed);
        if (queued) {
            config = (companion_s3_online_ai_target_config_t){
                .endpoint_url = parsed.endpoint_url,
                .bearer_token = parsed.bearer_token,
                .server_cert_pem = parsed.server_cert_pem,
                .timeout_ms = parsed.timeout_ms,
            };
            queued = companion_s3_online_ai_provisioning_owner_queue_configure(
                owner, &administrator, &config);
        }
    } else {
        queued = false;
    }
    return send_xiaozhi_status(http_request, queued ? "202 Accepted" : "400 Bad Request",
                               queued ? "QUEUED" : "REJECTED", queued ? "OK" : "INVALID_REQUEST");
}

static void clear_secret_buffer(void *buffer, size_t bytes) {
    volatile uint8_t *target = buffer;

    if (target == NULL) {
        return;
    }
    for (size_t index = 0U; index < bytes; ++index) {
        target[index] = 0U;
    }
}

static esp_err_t
send_espclaw_provider_status(httpd_req_t *http_request,
                             const companion_s3_espclaw_provider_provisioning_owner_t *owner) {
    companion_s3_espclaw_provider_status_t status;
    char response[320];
    int length;

    if (http_request == NULL || owner == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    companion_s3_espclaw_provider_provisioning_owner_status(owner, &status);
    length = snprintf(
        response, sizeof(response),
        "{\"llmConfigured\":%s,\"qqConfigured\":%s,"
        "\"feishuConfigured\":%s,\"telegramConfigured\":%s,"
        "\"wechatConfigured\":%s,\"braveConfigured\":%s,"
        "\"tavilyConfigured\":%s,\"restartRequired\":%s}",
        status.llm_configured ? "true" : "false", status.qq_configured ? "true" : "false",
        status.feishu_configured ? "true" : "false", status.telegram_configured ? "true" : "false",
        status.wechat_configured ? "true" : "false", status.brave_configured ? "true" : "false",
        status.tavily_configured ? "true" : "false", status.restart_required ? "true" : "false");
    if (length < 0 || (size_t)length >= sizeof(response) ||
        httpd_resp_set_status(http_request, "200 OK") != ESP_OK ||
        httpd_resp_set_type(http_request, "application/json") != ESP_OK ||
        httpd_resp_set_hdr(http_request, "Cache-Control", "no-store") != ESP_OK) {
        return ESP_FAIL;
    }
    return httpd_resp_send(http_request, response, length);
}

static esp_err_t espclaw_provider_config_handler(httpd_req_t *http_request) {
    uint32_t session_id;
    uint32_t now_ms;
    companion_s3_session_grant_t administrator = {0};
    companion_s3_lan_http_runtime_t *runtime;
    QueueHandle_t queue;
    SemaphoreHandle_t runtime_mutex;
    companion_s3_espclaw_provider_provisioning_owner_t *owner;
    bool authorized;
    bool queued = false;

    if (http_request == NULL || !parse_session_id(http_request, &session_id) ||
        !runtime_lock(&runtime, &queue, &runtime_mutex, false)) {
        return send_xiaozhi_status(http_request, "401 Unauthorized", "REJECTED", "AUTH_REQUIRED");
    }
    (void)queue;
    now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    authorized = current_session_grant(runtime, session_id, now_ms, true, &administrator);
    if (!release_runtime_and_state(runtime_mutex)) {
        return ESP_FAIL;
    }
    if (!authorized) {
        return send_xiaozhi_status(http_request, "401 Unauthorized", "REJECTED", "AUTH_REQUIRED");
    }
    owner = server_context.espclaw_provider_provisioning_owner;
    if (owner == NULL) {
        return send_xiaozhi_status(http_request, "503 Service Unavailable", "REJECTED",
                                   "ESPCLAW_PROVIDER_UNAVAILABLE");
    }
    if (companion_s3_espclaw_provider_provisioning_owner_state(owner) ==
        COMPANION_S3_ESPCLAW_PROVIDER_OWNER_FAULT) {
        return send_xiaozhi_status(http_request, "503 Service Unavailable", "REJECTED",
                                   "ESPCLAW_PROVIDER_FAULT");
    }
    if (http_request->method == HTTP_GET) {
        return send_espclaw_provider_status(http_request, owner);
    }
    if (http_request->method == HTTP_DELETE) {
        queued =
            companion_s3_espclaw_provider_provisioning_owner_queue_revoke(owner, &administrator);
    } else if (http_request->method == HTTP_POST) {
        char *body = heap_caps_calloc(1U, COMPANION_S3_ESPCLAW_PROVIDER_HTTP_BODY_CAPACITY + 1U,
                                      MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        companion_s3_espclaw_provider_request_t *request =
            heap_caps_calloc(1U, sizeof(*request), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        size_t body_bytes = 0U;
        bool parsed;

        if (body == NULL || request == NULL) {
            clear_secret_buffer(body, COMPANION_S3_ESPCLAW_PROVIDER_HTTP_BODY_CAPACITY + 1U);
            clear_secret_buffer(request, sizeof(*request));
            heap_caps_free(request);
            heap_caps_free(body);
            return send_xiaozhi_status(http_request, "503 Service Unavailable", "REJECTED",
                                       "RESOURCE_BUSY");
        }
        if (!receive_lan_body(http_request, body,
                              COMPANION_S3_ESPCLAW_PROVIDER_HTTP_BODY_CAPACITY + 1U, &body_bytes)) {
            clear_secret_buffer(body, COMPANION_S3_ESPCLAW_PROVIDER_HTTP_BODY_CAPACITY + 1U);
            clear_secret_buffer(request, sizeof(*request));
            heap_caps_free(request);
            heap_caps_free(body);
            return send_xiaozhi_status(http_request, "400 Bad Request", "REJECTED",
                                       "INVALID_REQUEST");
        }
        parsed = companion_s3_espclaw_provider_http_parse_config((const uint8_t *)body, body_bytes,
                                                                 request);
        if (parsed) {
            queued = companion_s3_espclaw_provider_provisioning_owner_queue_configure(
                owner, &administrator, request);
        }
        clear_secret_buffer(request, sizeof(*request));
        clear_secret_buffer(body, COMPANION_S3_ESPCLAW_PROVIDER_HTTP_BODY_CAPACITY + 1U);
        heap_caps_free(request);
        heap_caps_free(body);
        if (!parsed) {
            return send_xiaozhi_status(http_request, "400 Bad Request", "REJECTED",
                                       "INVALID_REQUEST");
        }
    } else {
        return send_xiaozhi_status(http_request, "400 Bad Request", "REJECTED", "INVALID_REQUEST");
    }
    return send_xiaozhi_status(http_request, queued ? "202 Accepted" : "409 Conflict",
                               queued ? "QUEUED" : "REJECTED", queued ? "OK" : "RESOURCE_BUSY");
}

static esp_err_t wifi_config_handler(httpd_req_t *http_request) {
    char body[COMPANION_S3_WIFI_HTTP_BODY_CAPACITY + 1U] = {0};
    size_t body_bytes = 0U;
    uint32_t session_id;
    uint32_t now_ms;
    companion_s3_session_grant_t administrator = {0};
    companion_s3_lan_http_runtime_t *runtime;
    QueueHandle_t queue;
    SemaphoreHandle_t runtime_mutex;
    companion_s3_wifi_provisioning_owner_t *owner;
    bool authorized;
    bool queued = false;

    if (http_request == NULL ||
        (!parse_session_id(http_request, &session_id) &&
         !establish_bootstrap_session(http_request, (uint32_t)(esp_timer_get_time() / 1000LL),
                                      &session_id)) ||
        !runtime_lock(&runtime, &queue, &runtime_mutex, false)) {
        return send_xiaozhi_status(http_request, "401 Unauthorized", "REJECTED", "AUTH_REQUIRED");
    }
    (void)queue;
    now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    authorized = current_session_grant(runtime, session_id, now_ms, true, &administrator);
    if (!release_runtime_and_state(runtime_mutex)) {
        return ESP_FAIL;
    }
    if (!authorized) {
        return send_xiaozhi_status(http_request, "401 Unauthorized", "REJECTED", "AUTH_REQUIRED");
    }
    owner = server_context.wifi_provisioning_owner;
    if (owner == NULL) {
        return send_xiaozhi_status(http_request, "503 Service Unavailable", "REJECTED",
                                   "WIFI_PROVISIONING_UNAVAILABLE");
    }
    if (!receive_lan_body(http_request, body, sizeof(body), &body_bytes)) {
        return send_xiaozhi_status(http_request, "400 Bad Request", "REJECTED", "INVALID_REQUEST");
    }
    if (http_request->method == HTTP_POST) {
        companion_s3_wifi_http_config_request_t parsed = {0};

        if (companion_s3_wifi_http_parse_config((const uint8_t *)body, body_bytes, &parsed)) {
            const companion_s3_wifi_credentials_input_t credentials = {
                .ssid = parsed.ssid,
                .password = parsed.password,
            };
            queued = companion_s3_wifi_provisioning_owner_queue_configure(owner, &administrator,
                                                                          &credentials);
        }
    } else if (http_request->method == HTTP_DELETE &&
               companion_s3_wifi_http_parse_revoke((const uint8_t *)body, body_bytes)) {
        queued = companion_s3_wifi_provisioning_owner_queue_revoke(owner, &administrator);
    }
    return send_xiaozhi_status(http_request, queued ? "202 Accepted" : "400 Bad Request",
                               queued ? "QUEUED" : "REJECTED", queued ? "OK" : "INVALID_REQUEST");
}

static esp_err_t session_bootstrap_handler(httpd_req_t *http_request) {
    uint8_t body[COMPANION_S3_SESSION_BOOTSTRAP_BODY_CAPACITY + 1U];
    size_t body_bytes = 0U;
    uint32_t now_ms;
    companion_s3_session_bootstrap_body_t parsed = {0};
    companion_s3_session_grant_t grant = {0};
    companion_s3_remote_policy_state_t bridge_snapshot = {0};
    companion_s3_session_bootstrap_target_adapter_t *adapter;
    companion_s3_lan_http_runtime_t *runtime;
    QueueHandle_t queue;
    SemaphoreHandle_t runtime_mutex;

    if (http_request == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    bool issued = false;

    if (server_context.session_bootstrap_adapter == NULL &&
        server_context.administrator_pairing == NULL) {
        return send_session_status(http_request, "503 Service Unavailable", "REJECTED",
                                   "SESSION_BOOTSTRAP_UNAVAILABLE", NULL);
    }
    if (!receive_lan_body(http_request, (char *)body, sizeof(body), &body_bytes) ||
        !companion_s3_session_bootstrap_parse_body(body, body_bytes, &parsed)) {
        return send_session_status(http_request, "400 Bad Request", "REJECTED", "INVALID_REQUEST",
                                   NULL);
    }
    now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    adapter = server_context.session_bootstrap_adapter;
    if (adapter != NULL) {
        issued = companion_s3_session_bootstrap_target_adapter_issue(adapter, parsed.requested_role,
                                                                     now_ms, &grant);
    }
    if (!issued && parsed.requested_role == COMPANION_ROLE_ADMINISTRATOR &&
        server_context.administrator_pairing != NULL) {
        char proof[COMPANION_S3_ADMINISTRATOR_PAIRING_CODE_CAPACITY] = {0};

        if (httpd_req_get_hdr_value_str(http_request, COMPANION_S3_LAN_HTTP_PAIRING_HEADER, proof,
                                        sizeof(proof)) == ESP_OK) {
            issued = companion_s3_administrator_pairing_issue(server_context.administrator_pairing,
                                                              proof, strlen(proof), now_ms, &grant);
        }
        clear_secret_buffer(proof, sizeof(proof));
    }
    if (!issued) {
        return send_session_status(http_request, "401 Unauthorized", "REJECTED", "AUTH_REQUIRED",
                                   NULL);
    }
    if (!runtime_lock(&runtime, &queue, &runtime_mutex, false)) {
        return send_session_status(http_request, "503 Service Unavailable", "REJECTED",
                                   "RESOURCE_BUSY", NULL);
    }
    (void)queue;
    if (server_context.espclaw_bridge != NULL) {
        bridge_snapshot = server_context.espclaw_bridge->agent.policy;
    }
    if (server_context.espclaw_bridge == NULL ||
        !companion_s3_espclaw_target_bridge_set_session(server_context.espclaw_bridge, grant.role,
                                                        grant.session_id, grant.started_ms,
                                                        grant.temporary_photo_granted) ||
        !companion_s3_lan_http_runtime_set_session(runtime, grant.role, grant.session_id,
                                                   grant.started_ms,
                                                   grant.temporary_photo_granted)) {
        restore_espclaw_policy(&bridge_snapshot);
        if (!release_runtime_and_state(runtime_mutex)) {
            return ESP_FAIL;
        }
        return send_session_status(http_request, "503 Service Unavailable", "REJECTED",
                                   "RESOURCE_BUSY", NULL);
    }
    server_context.session_member_id = 0U;
    server_context.session_member_epoch = 0U;
    server_context.session_permissions =
        grant.role == COMPANION_ROLE_ADMINISTRATOR ? COMPANION_S3_MEMBER_PERM_ALL : 0U;
    server_context.session_forever = true;
    server_context.session_expires_at_unix_ms = 0;
    if (!release_runtime_and_state(runtime_mutex)) {
        return ESP_FAIL;
    }
    return send_session_status(http_request, "201 Created", "ACCEPTED", "OK", &grant);
}

static esp_err_t owner_status_handler(httpd_req_t *http_request) {
    companion_s3_owner_state_t state;
    const char *reason = "CREDENTIAL_UNAVAILABLE";
    if (!companion_s3_owner_identity_target_status(server_context.owner_identity, &state,
                                                   &reason)) {
        return send_session_status(http_request, "503 Service Unavailable", "REJECTED", reason,
                                   NULL);
    }
    const char *name = state == COMPANION_S3_OWNER_ACTIVE    ? "ACTIVE"
                       : state == COMPANION_S3_OWNER_PENDING ? "PENDING"
                       : state == COMPANION_S3_OWNER_EMPTY   ? "EMPTY"
                                                             : "FAULT";
    return send_session_status(http_request, "200 OK", name, reason, NULL);
}

static bool set_session_with_member(companion_role_t role, uint32_t session_id, uint32_t started_ms,
                                    bool temporary_photo_granted, uint32_t member_id,
                                    uint32_t member_epoch, uint16_t permissions, bool forever,
                                    int64_t expires_at_unix_ms);
static void revoke_member_session(uint32_t member_id);

static bool add_permissions_array(cJSON *object, const char *key, uint16_t permissions) {
    cJSON *array = cJSON_AddArrayToObject(object, key);
    if (array == NULL) {
        return false;
    }
    for (uint8_t i = 0U; i < COMPANION_S3_MEMBER_PERM_COUNT; ++i) {
        if ((permissions & (uint16_t)(1U << i)) != 0U) {
            const char *name = companion_s3_member_perm_name(i);
            cJSON *item = name == NULL ? NULL : cJSON_CreateString(name);
            if (item == NULL || !cJSON_AddItemToArray(array, item)) {
                cJSON_Delete(item);
                return false;
            }
        }
    }
    return true;
}

static bool add_member_fields(cJSON *entry, const companion_s3_member_view_t *view) {
    char id_text[16];
    if (entry == NULL || view == NULL) {
        return false;
    }
    const int id_len = snprintf(id_text, sizeof(id_text), "m%lu", (unsigned long)view->id);
    if (id_len <= 0 || (size_t)id_len >= sizeof(id_text)) {
        return false;
    }
    return cJSON_AddStringToObject(entry, "id", id_text) != NULL &&
           cJSON_AddStringToObject(entry, "name", view->name) != NULL &&
           cJSON_AddStringToObject(entry, "role", "authorized_member") != NULL &&
           cJSON_AddBoolToObject(entry, "forever", view->forever) != NULL &&
           (view->forever ? cJSON_AddNullToObject(entry, "expiresAtEpochMs") != NULL
                          : cJSON_AddNumberToObject(entry, "expiresAtEpochMs",
                                                    (double)view->expires_at_unix_ms) != NULL) &&
           cJSON_AddNumberToObject(entry, "credentialEpoch", view->credential_epoch) != NULL &&
           add_permissions_array(entry, "permissions", view->permissions);
}

static bool parse_permissions_json(const cJSON *array, uint16_t *permissions) {
    uint16_t mask = 0U;
    if (!cJSON_IsArray(array) || permissions == NULL ||
        cJSON_GetArraySize(array) > (int)COMPANION_S3_MEMBER_PERM_COUNT) {
        return false;
    }
    for (const cJSON *item = array->child; item != NULL; item = item->next) {
        uint16_t bit = 0U;
        if (!cJSON_IsString(item) || !companion_s3_member_perm_from_name(item->valuestring, &bit) ||
            (mask & bit) != 0U) {
            return false;
        }
        mask = (uint16_t)(mask | bit);
    }
    *permissions = mask;
    return true;
}

static bool parse_member_validity_json(const cJSON *root, bool *forever,
                                       int64_t *expires_at_unix_ms) {
    const cJSON *forever_item = cJSON_GetObjectItemCaseSensitive(root, "forever");
    const cJSON *expires_item = cJSON_GetObjectItemCaseSensitive(root, "expiresAtEpochMs");
    if (!cJSON_IsBool(forever_item) || forever == NULL || expires_at_unix_ms == NULL) {
        return false;
    }
    *forever = cJSON_IsTrue(forever_item);
    if (*forever) {
        if (expires_item != NULL && !cJSON_IsNull(expires_item)) {
            return false;
        }
        *expires_at_unix_ms = 0;
        return true;
    }
    if (!cJSON_IsNumber(expires_item) ||
        expires_item->valuedouble < (double)COMPANION_S3_MEMBER_MIN_EXPIRY_UNIX_MS ||
        expires_item->valuedouble >= (double)COMPANION_S3_MEMBER_MAX_EXPIRY_UNIX_MS) {
        return false;
    }
    const int64_t parsed = (int64_t)expires_item->valuedouble;
    if ((double)parsed != expires_item->valuedouble) {
        return false;
    }
    *expires_at_unix_ms = parsed;
    return true;
}

static esp_err_t send_json_response(httpd_req_t *http_request, const char *status, cJSON *root) {
    char *encoded = root == NULL ? NULL : cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (encoded == NULL) {
        return send_session_status(http_request, "503 Service Unavailable", "REJECTED",
                                   "RESOURCE_BUSY", NULL);
    }
    esp_err_t result = httpd_resp_set_status(http_request, status);
    if (result == ESP_OK) {
        result = httpd_resp_set_type(http_request, "application/json");
    }
    if (result == ESP_OK) {
        result = httpd_resp_set_hdr(http_request, "Cache-Control", "no-store");
    }
    if (result == ESP_OK) {
        result = httpd_resp_send(http_request, encoded, HTTPD_RESP_USE_STRLEN);
    }
    clear_secret_buffer(encoded, strlen(encoded));
    cJSON_free(encoded);
    return result;
}

static esp_err_t send_login_grant(httpd_req_t *http_request,
                                  const companion_s3_session_grant_t *grant, const char *id,
                                  const char *name, uint16_t permissions, bool forever,
                                  int64_t expires_at_unix_ms) {
    cJSON *root = cJSON_CreateObject();
    const bool encoded =
        root != NULL && cJSON_AddNumberToObject(root, "schemaVersion", 1) != NULL &&
        cJSON_AddStringToObject(root, "state", "ACCEPTED") != NULL &&
        cJSON_AddStringToObject(root, "reason", "OK") != NULL &&
        cJSON_AddStringToObject(root, "role", session_role_name(grant->role)) != NULL &&
        cJSON_AddNumberToObject(root, "sessionId", grant->session_id) != NULL &&
        cJSON_AddNumberToObject(root, "startedMs", grant->started_ms) != NULL &&
        cJSON_AddBoolToObject(root, "temporaryPhotoGranted", false) != NULL &&
        cJSON_AddStringToObject(root, "id", id) != NULL &&
        cJSON_AddStringToObject(root, "name", name) != NULL &&
        cJSON_AddBoolToObject(root, "forever", forever) != NULL &&
        (forever ? cJSON_AddNullToObject(root, "expiresAtEpochMs") != NULL
                 : cJSON_AddNumberToObject(root, "expiresAtEpochMs", (double)expires_at_unix_ms) !=
                       NULL) &&
        add_permissions_array(root, "permissions", permissions);
    if (!encoded) {
        cJSON_Delete(root);
        return ESP_FAIL;
    }
    return send_json_response(http_request, "201 Created", root);
}

static esp_err_t owner_credentials_handler(httpd_req_t *http_request) {
    char body[256] = {0};
    char proof[COMPANION_S3_ADMINISTRATOR_PAIRING_CODE_CAPACITY] = {0};
    char owner_name[COMPANION_UART_OWNER_PROVISION_NAME_BYTES + 1U] = {0};
    companion_s3_member_view_t member_view = {0};
    bool is_member_login = false;
    size_t body_bytes = 0U;
    companion_s3_session_grant_t grant = {0};
    const char *reason = "INVALID_REQUEST";
    const bool setup = strcmp(http_request->uri, "/api/v1/owner") == 0;
    cJSON *root = NULL;
    cJSON *pin = NULL;

    if (server_context.owner_identity == NULL) {
        return send_session_status(http_request, "503 Service Unavailable", "REJECTED",
                                   "CREDENTIAL_UNAVAILABLE", NULL);
    }
    if (receive_lan_body(http_request, body, sizeof(body), &body_bytes)) {
        const char *end = NULL;
        root = cJSON_ParseWithLengthOpts(body, body_bytes + 1U, &end, true);
        pin = cJSON_GetObjectItemCaseSensitive(root, "pin");
        const cJSON *name = cJSON_GetObjectItemCaseSensitive(root, "name");
        if (cJSON_IsObject(root) && cJSON_IsString(pin) &&
            cJSON_GetArraySize(root) == (setup ? 2 : 1) && (!setup || cJSON_IsString(name))) {
            const uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
            if (setup) {
                (void)httpd_req_get_hdr_value_str(
                    http_request, COMPANION_S3_LAN_HTTP_PAIRING_HEADER, proof, sizeof(proof));
                reason = companion_s3_owner_identity_target_begin(
                    server_context.owner_identity, server_context.administrator_pairing, proof,
                    strlen(proof), pin->valuestring, strlen(pin->valuestring),
                    (const uint8_t *)name->valuestring, strlen(name->valuestring), now_ms);
            } else {
                reason = companion_s3_owner_identity_target_login(
                    server_context.owner_identity, pin->valuestring, strlen(pin->valuestring),
                    now_ms, &grant, owner_name);
                if (strcmp(reason, "AUTH_REQUIRED") == 0 &&
                    server_context.member_directory != NULL) {
                    int64_t now_unix_ms = 0;
                    const bool clock_ready = current_wall_clock_unix_ms(&now_unix_ms);
                    const char *member_reason = companion_s3_member_directory_target_login(
                        server_context.member_directory, pin->valuestring, strlen(pin->valuestring),
                        clock_ready, now_unix_ms, now_ms, &grant, &member_view);
                    if (strcmp(member_reason, "OK") == 0) {
                        companion_s3_owner_identity_target_clear_login_failure(
                            server_context.owner_identity);
                        is_member_login = true;
                        reason = "OK";
                    } else if (strcmp(member_reason, "CREDENTIAL_EXPIRED") == 0 ||
                               strcmp(member_reason, "TIME_NOT_READY") == 0 ||
                               strcmp(member_reason, "PERSISTENCE_FAILED") == 0) {
                        reason = member_reason;
                    }
                }
            }
        }
    }
    if (cJSON_IsString(pin)) {
        clear_secret_buffer(pin->valuestring, strlen(pin->valuestring));
    }
    cJSON_Delete(root);
    clear_secret_buffer(body, sizeof(body));
    clear_secret_buffer(proof, sizeof(proof));
    if (strcmp(reason, "OK") == 0) {
        if (is_member_login) {
            if (set_session_with_member(grant.role, grant.session_id, grant.started_ms, false,
                                        member_view.id, member_view.credential_epoch,
                                        member_view.permissions, member_view.forever,
                                        member_view.expires_at_unix_ms)) {
                char member_id_text[16] = {0};
                (void)snprintf(member_id_text, sizeof(member_id_text), "m%lu",
                               (unsigned long)member_view.id);
                return send_login_grant(http_request, &grant, member_id_text, member_view.name,
                                        member_view.permissions, member_view.forever,
                                        member_view.expires_at_unix_ms);
            }
        } else if (companion_s3_lan_http_server_set_session(grant.role, grant.session_id,
                                                            grant.started_ms,
                                                            grant.temporary_photo_granted)) {
            return send_login_grant(http_request, &grant, "administrator", owner_name,
                                    COMPANION_S3_MEMBER_PERM_ALL, true, 0);
        }
        reason = "RESOURCE_BUSY";
    }
    const bool pending = strcmp(reason, "U5_PENDING") == 0;
    const bool locked = strcmp(reason, "LOGIN_LOCKED") == 0;
    const char *status = pending                                     ? "202 Accepted"
                         : locked                                    ? "429 Too Many Requests"
                         : strcmp(reason, "INVALID_REQUEST") == 0    ? "400 Bad Request"
                         : strcmp(reason, "AUTH_REQUIRED") == 0      ? "401 Unauthorized"
                         : strcmp(reason, "CREDENTIAL_EXPIRED") == 0 ? "403 Forbidden"
                         : strcmp(reason, "TIME_NOT_READY") == 0 ||
                                 strcmp(reason, "PERSISTENCE_FAILED") == 0 ||
                                 strcmp(reason, "RESOURCE_BUSY") == 0
                             ? "503 Service Unavailable"
                             : "409 Conflict";
    return send_session_status(http_request, status, pending ? "PENDING" : "REJECTED", reason,
                               NULL);
}

static companion_s3_session_check_t authorize_session_permission(uint32_t session_id,
                                                                 bool require_administrator,
                                                                 uint16_t required_perm,
                                                                 bool *authenticated) {
    companion_s3_lan_http_runtime_t *runtime;
    QueueHandle_t queue;
    SemaphoreHandle_t mutex;
    if (authenticated != NULL) {
        *authenticated = false;
    }
    if (session_id == 0U) {
        return COMPANION_S3_SESSION_CHECK_DENIED;
    }
    const lan_http_lock_result_t lock = runtime_try_lock(&runtime, &queue, &mutex, false);
    if (lock != LAN_HTTP_LOCK_ACQUIRED) {
        return session_lock_failure(lock);
    }
    (void)queue;
    const uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    const bool allowed = session_has_permission_locked(
        runtime, session_id, now_ms, require_administrator, required_perm, authenticated);
    if (!release_runtime_and_state(mutex)) {
        return COMPANION_S3_SESSION_CHECK_UNAVAILABLE;
    }
    return allowed ? COMPANION_S3_SESSION_CHECK_CURRENT : COMPANION_S3_SESSION_CHECK_DENIED;
}

static esp_err_t send_auth_check_failure(httpd_req_t *http_request,
                                         companion_s3_session_check_t check, bool authenticated) {
    if (check != COMPANION_S3_SESSION_CHECK_DENIED) {
        return send_session_status(http_request, "503 Service Unavailable", "REJECTED",
                                   "RESOURCE_BUSY", NULL);
    }
    return send_session_status(http_request, authenticated ? "403 Forbidden" : "401 Unauthorized",
                               "REJECTED", authenticated ? "PERMISSION_DENIED" : "AUTH_REQUIRED",
                               NULL);
}

static const char *member_error_http_status(const char *reason) {
    if (strcmp(reason, "INVALID_REQUEST") == 0) {
        return "400 Bad Request";
    }
    if (strcmp(reason, "NOT_FOUND") == 0) {
        return "404 Not Found";
    }
    if (strcmp(reason, "CAPACITY_REACHED") == 0) {
        return "409 Conflict";
    }
    return "503 Service Unavailable";
}

static esp_err_t members_handler(httpd_req_t *http_request) {
    uint32_t session_id = 0U;
    bool authenticated = false;
    if (http_request == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!parse_session_id(http_request, &session_id)) {
        return send_session_status(http_request, "401 Unauthorized", "REJECTED", "AUTH_REQUIRED",
                                   NULL);
    }
    const companion_s3_session_check_t check =
        authorize_session_permission(session_id, true, 0U, &authenticated);
    if (check != COMPANION_S3_SESSION_CHECK_CURRENT) {
        return send_auth_check_failure(http_request, check, authenticated);
    }
    if (server_context.member_directory == NULL) {
        return send_session_status(http_request, "503 Service Unavailable", "REJECTED",
                                   "CREDENTIAL_UNAVAILABLE", NULL);
    }
    if (http_request->method == HTTP_GET) {
        companion_s3_member_view_t views[COMPANION_S3_MEMBER_MAX_COUNT];
        size_t count = 0U;
        const char *reason = "RESOURCE_BUSY";
        if (!companion_s3_member_directory_target_list(server_context.member_directory, views,
                                                       COMPANION_S3_MEMBER_MAX_COUNT, &count,
                                                       &reason)) {
            return send_session_status(http_request, member_error_http_status(reason), "REJECTED",
                                       reason, NULL);
        }
        cJSON *root = cJSON_CreateObject();
        cJSON *members = root == NULL ? NULL : cJSON_AddArrayToObject(root, "members");
        bool ok = members != NULL && cJSON_AddNumberToObject(root, "schemaVersion", 1) != NULL &&
                  cJSON_AddStringToObject(root, "state", "ACCEPTED") != NULL &&
                  cJSON_AddStringToObject(root, "reason", "OK") != NULL;
        for (size_t i = 0U; ok && i < count; ++i) {
            cJSON *entry = cJSON_CreateObject();
            ok = add_member_fields(entry, &views[i]) && cJSON_AddItemToArray(members, entry);
            if (!ok) {
                cJSON_Delete(entry);
            }
        }
        if (!ok) {
            cJSON_Delete(root);
            return send_session_status(http_request, "503 Service Unavailable", "REJECTED",
                                       "RESOURCE_BUSY", NULL);
        }
        return send_json_response(http_request, "200 OK", root);
    }
    char body[512] = {0};
    size_t body_bytes = 0U;
    if (!receive_lan_body(http_request, body, sizeof(body), &body_bytes)) {
        return send_session_status(http_request, "400 Bad Request", "REJECTED", "INVALID_REQUEST",
                                   NULL);
    }
    cJSON *req = cJSON_ParseWithLengthOpts(body, body_bytes + 1U, NULL, true);
    clear_secret_buffer(body, sizeof(body));
    if (!cJSON_IsObject(req)) {
        cJSON_Delete(req);
        return send_session_status(http_request, "400 Bad Request", "REJECTED", "INVALID_REQUEST",
                                   NULL);
    }
    if (strcmp(http_request->uri, "/api/v1/members") == 0) {
        const cJSON *name_item = cJSON_GetObjectItemCaseSensitive(req, "name");
        const cJSON *perms_item = cJSON_GetObjectItemCaseSensitive(req, "permissions");
        bool forever = true;
        int64_t expires_at = 0;
        uint16_t permissions = 0U;
        const int field_count = cJSON_GetArraySize(req);
        const bool has_expires = cJSON_GetObjectItemCaseSensitive(req, "expiresAtEpochMs") != NULL;
        if (!cJSON_IsString(name_item) || !parse_permissions_json(perms_item, &permissions) ||
            !parse_member_validity_json(req, &forever, &expires_at) ||
            field_count != (has_expires ? 4 : 3)) {
            cJSON_Delete(req);
            return send_session_status(http_request, "400 Bad Request", "REJECTED",
                                       "INVALID_REQUEST", NULL);
        }
        companion_s3_member_view_t created = {0};
        char generated_pin[COMPANION_S3_MEMBER_PIN_DIGITS + 1U] = {0};
        const char *reason = companion_s3_member_directory_target_create(
            server_context.member_directory, (const uint8_t *)name_item->valuestring,
            strlen(name_item->valuestring), forever, expires_at, permissions, &created,
            generated_pin);
        cJSON_Delete(req);
        if (strcmp(reason, "OK") != 0) {
            clear_secret_buffer(generated_pin, sizeof(generated_pin));
            return send_session_status(http_request, member_error_http_status(reason), "REJECTED",
                                       reason, NULL);
        }
        cJSON *resp = cJSON_CreateObject();
        cJSON *member_obj = resp == NULL ? NULL : cJSON_AddObjectToObject(resp, "member");
        const bool ok = member_obj != NULL &&
                        cJSON_AddNumberToObject(resp, "schemaVersion", 1) != NULL &&
                        cJSON_AddStringToObject(resp, "state", "ACCEPTED") != NULL &&
                        cJSON_AddStringToObject(resp, "reason", "OK") != NULL &&
                        cJSON_AddStringToObject(resp, "pin", generated_pin) != NULL &&
                        add_member_fields(member_obj, &created);
        clear_secret_buffer(generated_pin, sizeof(generated_pin));
        if (!ok) {
            cJSON_Delete(resp);
            return send_session_status(http_request, "503 Service Unavailable", "REJECTED",
                                       "RESOURCE_BUSY", NULL);
        }
        return send_json_response(http_request, "201 Created", resp);
    }
    const cJSON *id_item = cJSON_GetObjectItemCaseSensitive(req, "id");
    uint32_t member_id = 0U;
    if (!cJSON_IsString(id_item) ||
        !companion_s3_member_parse_id(id_item->valuestring, &member_id)) {
        cJSON_Delete(req);
        return send_session_status(http_request, "400 Bad Request", "REJECTED", "INVALID_REQUEST",
                                   NULL);
    }
    if (strcmp(http_request->uri, "/api/v1/members/update") == 0) {
        const cJSON *name_item = cJSON_GetObjectItemCaseSensitive(req, "name");
        const cJSON *perms_item = cJSON_GetObjectItemCaseSensitive(req, "permissions");
        bool forever = true;
        int64_t expires_at = 0;
        uint16_t permissions = 0U;
        const int field_count = cJSON_GetArraySize(req);
        const bool has_expires = cJSON_GetObjectItemCaseSensitive(req, "expiresAtEpochMs") != NULL;
        if (!cJSON_IsString(name_item) || !parse_permissions_json(perms_item, &permissions) ||
            !parse_member_validity_json(req, &forever, &expires_at) ||
            field_count != (has_expires ? 5 : 4)) {
            cJSON_Delete(req);
            return send_session_status(http_request, "400 Bad Request", "REJECTED",
                                       "INVALID_REQUEST", NULL);
        }
        companion_s3_member_view_t updated = {0};
        const char *reason = companion_s3_member_directory_target_update(
            server_context.member_directory, member_id, (const uint8_t *)name_item->valuestring,
            strlen(name_item->valuestring), forever, expires_at, permissions, &updated);
        cJSON_Delete(req);
        if (strcmp(reason, "OK") != 0) {
            return send_session_status(http_request, member_error_http_status(reason), "REJECTED",
                                       reason, NULL);
        }
        revoke_member_session(member_id);
        cJSON *resp = cJSON_CreateObject();
        cJSON *member_obj = resp == NULL ? NULL : cJSON_AddObjectToObject(resp, "member");
        const bool ok = member_obj != NULL &&
                        cJSON_AddNumberToObject(resp, "schemaVersion", 1) != NULL &&
                        cJSON_AddStringToObject(resp, "state", "ACCEPTED") != NULL &&
                        cJSON_AddStringToObject(resp, "reason", "OK") != NULL &&
                        add_member_fields(member_obj, &updated);
        if (!ok) {
            cJSON_Delete(resp);
            return send_session_status(http_request, "503 Service Unavailable", "REJECTED",
                                       "RESOURCE_BUSY", NULL);
        }
        return send_json_response(http_request, "200 OK", resp);
    }
    if (strcmp(http_request->uri, "/api/v1/members/reset-password") == 0) {
        if (cJSON_GetArraySize(req) != 1) {
            cJSON_Delete(req);
            return send_session_status(http_request, "400 Bad Request", "REJECTED",
                                       "INVALID_REQUEST", NULL);
        }
        cJSON_Delete(req);
        char generated_pin[COMPANION_S3_MEMBER_PIN_DIGITS + 1U] = {0};
        uint32_t new_epoch = 0U;
        const char *reason = companion_s3_member_directory_target_reset_pin(
            server_context.member_directory, member_id, generated_pin, &new_epoch);
        if (strcmp(reason, "OK") != 0) {
            clear_secret_buffer(generated_pin, sizeof(generated_pin));
            return send_session_status(http_request, member_error_http_status(reason), "REJECTED",
                                       reason, NULL);
        }
        revoke_member_session(member_id);
        char id_text[16];
        (void)snprintf(id_text, sizeof(id_text), "m%lu", (unsigned long)member_id);
        cJSON *resp = cJSON_CreateObject();
        const bool ok = resp != NULL && cJSON_AddNumberToObject(resp, "schemaVersion", 1) != NULL &&
                        cJSON_AddStringToObject(resp, "state", "ACCEPTED") != NULL &&
                        cJSON_AddStringToObject(resp, "reason", "OK") != NULL &&
                        cJSON_AddStringToObject(resp, "id", id_text) != NULL &&
                        cJSON_AddStringToObject(resp, "pin", generated_pin) != NULL &&
                        cJSON_AddNumberToObject(resp, "credentialEpoch", new_epoch) != NULL;
        clear_secret_buffer(generated_pin, sizeof(generated_pin));
        if (!ok) {
            cJSON_Delete(resp);
            return send_session_status(http_request, "503 Service Unavailable", "REJECTED",
                                       "RESOURCE_BUSY", NULL);
        }
        return send_json_response(http_request, "200 OK", resp);
    }
    if (strcmp(http_request->uri, "/api/v1/members/delete") == 0) {
        if (cJSON_GetArraySize(req) != 1) {
            cJSON_Delete(req);
            return send_session_status(http_request, "400 Bad Request", "REJECTED",
                                       "INVALID_REQUEST", NULL);
        }
        cJSON_Delete(req);
        const char *reason =
            companion_s3_member_directory_target_delete(server_context.member_directory, member_id);
        if (strcmp(reason, "OK") != 0) {
            return send_session_status(http_request, member_error_http_status(reason), "REJECTED",
                                       reason, NULL);
        }
        revoke_member_session(member_id);
        char id_text[16];
        (void)snprintf(id_text, sizeof(id_text), "m%lu", (unsigned long)member_id);
        cJSON *resp = cJSON_CreateObject();
        const bool ok = resp != NULL && cJSON_AddNumberToObject(resp, "schemaVersion", 1) != NULL &&
                        cJSON_AddStringToObject(resp, "state", "ACCEPTED") != NULL &&
                        cJSON_AddStringToObject(resp, "reason", "OK") != NULL &&
                        cJSON_AddStringToObject(resp, "id", id_text) != NULL;
        if (!ok) {
            cJSON_Delete(resp);
            return send_session_status(http_request, "503 Service Unavailable", "REJECTED",
                                       "RESOURCE_BUSY", NULL);
        }
        return send_json_response(http_request, "200 OK", resp);
    }
    cJSON_Delete(req);
    return send_session_status(http_request, "400 Bad Request", "REJECTED", "INVALID_REQUEST",
                               NULL);
}

static esp_err_t send_radios_snapshot(httpd_req_t *http_request, const char *http_status,
                                      const char *state, const char *reason,
                                      const companion_s3_radio_snapshot_t *snapshot) {
    cJSON *root = cJSON_CreateObject();
    cJSON *wifi = root == NULL ? NULL : cJSON_AddObjectToObject(root, "wifi");
    cJSON *bt = root == NULL ? NULL : cJSON_AddObjectToObject(root, "bluetooth");
    const bool ok =
        wifi != NULL && bt != NULL && cJSON_AddNumberToObject(root, "schemaVersion", 1) != NULL &&
        cJSON_AddStringToObject(root, "state", state) != NULL &&
        cJSON_AddStringToObject(root, "reason", reason) != NULL &&
        cJSON_AddBoolToObject(wifi, "enabled", snapshot->wifi_enabled) != NULL &&
        cJSON_AddStringToObject(wifi, "status",
                                companion_s3_radio_status_name(snapshot->wifi_status)) != NULL &&
        cJSON_AddBoolToObject(bt, "enabled", snapshot->bluetooth_enabled) != NULL &&
        cJSON_AddStringToObject(
            bt, "status", companion_s3_radio_status_name(snapshot->bluetooth_status)) != NULL &&
        cJSON_AddStringToObject(bt, "reason",
                                snapshot->bluetooth_reason != NULL ? snapshot->bluetooth_reason
                                                                   : "OK") != NULL;
    if (!ok) {
        cJSON_Delete(root);
        return send_session_status(http_request, "503 Service Unavailable", "REJECTED",
                                   "RESOURCE_BUSY", NULL);
    }
    return send_json_response(http_request, http_status, root);
}

static esp_err_t radios_handler(httpd_req_t *http_request) {
    uint32_t session_id = 0U;
    bool authenticated = false;
    companion_s3_radio_snapshot_t snapshot = {0};

    if (http_request == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!parse_session_id(http_request, &session_id)) {
        return send_session_status(http_request, "401 Unauthorized", "REJECTED", "AUTH_REQUIRED",
                                   NULL);
    }
    const bool is_write = http_request->method == HTTP_POST;
    const companion_s3_session_check_t check = authorize_session_permission(
        session_id, false, is_write ? COMPANION_S3_MEMBER_PERM_NETWORK : 0U, &authenticated);
    if (check != COMPANION_S3_SESSION_CHECK_CURRENT) {
        return send_auth_check_failure(http_request, check, authenticated);
    }
    if (server_context.radio_control == NULL) {
        return send_session_status(http_request, "503 Service Unavailable", "REJECTED",
                                   "RADIO_UNAVAILABLE", NULL);
    }
    if (!is_write) {
        if (!companion_s3_radio_control_observe(server_context.radio_control, &snapshot)) {
            return send_session_status(http_request, "503 Service Unavailable", "REJECTED",
                                       "RADIO_UNAVAILABLE", NULL);
        }
        return send_radios_snapshot(http_request, "200 OK", "ACCEPTED", "OK", &snapshot);
    }
    char body[128] = {0};
    size_t body_bytes = 0U;
    if (!receive_lan_body(http_request, body, sizeof(body), &body_bytes)) {
        return send_session_status(http_request, "400 Bad Request", "REJECTED", "INVALID_REQUEST",
                                   NULL);
    }
    cJSON *req = cJSON_ParseWithLengthOpts(body, body_bytes + 1U, NULL, true);
    clear_secret_buffer(body, sizeof(body));
    const cJSON *radio_item = cJSON_GetObjectItemCaseSensitive(req, "radio");
    const cJSON *enabled_item = cJSON_GetObjectItemCaseSensitive(req, "enabled");
    companion_s3_radio_kind_t kind = COMPANION_S3_RADIO_WIFI;
    const bool valid = cJSON_IsObject(req) && cJSON_GetArraySize(req) == 2 &&
                       cJSON_IsString(radio_item) && cJSON_IsBool(enabled_item) &&
                       companion_s3_radio_kind_parse(radio_item->valuestring, &kind);
    const bool enabled = valid && cJSON_IsTrue(enabled_item);
    cJSON_Delete(req);
    if (!valid) {
        return send_session_status(http_request, "400 Bad Request", "REJECTED", "INVALID_REQUEST",
                                   NULL);
    }
    const char *reason = companion_s3_radio_control_set(server_context.radio_control, kind, enabled,
                                                        true, &snapshot);
    const bool accepted = strcmp(reason, "OK") == 0;
    const char *http_status = accepted ? "200 OK"
                              : strcmp(reason, "WIFI_ACTIVE_CONTROL_LINK") == 0 ||
                                      strcmp(reason, "BLE_POP_PROVIDER_UNAVAILABLE") == 0
                                  ? "409 Conflict"
                              : strcmp(reason, "INVALID_REQUEST") == 0 ? "400 Bad Request"
                                                                       : "503 Service Unavailable";
    return send_radios_snapshot(http_request, http_status, accepted ? "ACCEPTED" : "REJECTED",
                                reason, &snapshot);
}

static void record_wall_clock_anchor(int64_t unix_ms, uint64_t mono_ms) {
    companion_s3_lan_http_runtime_t *runtime;
    QueueHandle_t queue;
    SemaphoreHandle_t mutex;
    if (runtime_lock(&runtime, &queue, &mutex, false)) {
        (void)runtime;
        (void)queue;
        server_context.clock_anchor_ready = true;
        server_context.clock_anchor_unix_ms = unix_ms;
        server_context.clock_anchor_mono_ms = mono_ms;
        (void)release_runtime_and_state(mutex);
    }
}

static bool alarm_json_uint(const cJSON *root, const char *key, uint32_t maximum, uint32_t *value) {
    const cJSON *number = cJSON_GetObjectItemCaseSensitive(root, key);
    if (!cJSON_IsNumber(number) || !(number->valuedouble >= 0.0) ||
        !(number->valuedouble <= (double)maximum)) {
        return false;
    }
    *value = (uint32_t)number->valuedouble;
    return (double)*value == number->valuedouble;
}

static esp_err_t alarms_handler(httpd_req_t *http_request) {
    uint32_t session_id = 0U;
    bool authenticated = false;
    bool clock_updated = false;
    int64_t synced_unix_ms = 0;
    uint64_t synced_mono_ms = 0ULL;
    if (http_request == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!parse_session_id(http_request, &session_id)) {
        return send_session_status(http_request, "401 Unauthorized", "REJECTED", "AUTH_REQUIRED",
                                   NULL);
    }
    const companion_s3_session_check_t check = authorize_session_permission(
        session_id, false, COMPANION_S3_MEMBER_PERM_ALARM, &authenticated);
    if (check != COMPANION_S3_SESSION_CHECK_CURRENT) {
        return send_auth_check_failure(http_request, check, authenticated);
    }
    cJSON *root = NULL;
    if (http_request->method == HTTP_POST) {
        char body[1024] = {0};
        size_t bytes = 0U;
        if (!receive_lan_body(http_request, body, sizeof(body), &bytes) ||
            !companion_s3_alarm_json_text_valid(body, bytes)) {
            return send_session_status(http_request, "400 Bad Request", "REJECTED",
                                       "INVALID_REQUEST", NULL);
        }
        root = cJSON_ParseWithLengthOpts(body, bytes + 1U, NULL, true);
        if (!cJSON_IsObject(root)) {
            cJSON_Delete(root);
            return send_session_status(http_request, "400 Bad Request", "REJECTED",
                                       "INVALID_REQUEST", NULL);
        }
    }
    companion_s3_alarm_service_t *service = companion_s3_alarm_target_lock();
    if (service == NULL || !service->loaded) {
        const char *reason = service == NULL ? "RESOURCE_BUSY" : "NOT_AVAILABLE";
        if (service != NULL) {
            companion_s3_alarm_target_unlock();
        }
        cJSON_Delete(root);
        return send_session_status(http_request, "503 Service Unavailable", "REJECTED", reason,
                                   NULL);
    }
    const uint64_t now_ms = (uint64_t)esp_timer_get_time() / 1000U;
    const char *reason = "INVALID_REQUEST";
    char *response = NULL;
    if (http_request->method == HTTP_GET) {
        cJSON *snapshot = cJSON_CreateObject();
        cJSON *items = snapshot == NULL ? NULL : cJSON_AddArrayToObject(snapshot, "items");
        bool encoded =
            items != NULL &&
            cJSON_AddBoolToObject(snapshot, "clockReady",
                                  companion_s3_alarm_clock_ready(service, now_ms)) != NULL;
        for (size_t i = 0U; encoded && i < COMPANION_S3_ALARM_MAX_ITEMS; ++i) {
            const companion_s3_alarm_item_t *item = &service->state.items[i];
            if (item->id == 0U) {
                continue;
            }
            cJSON *entry = cJSON_CreateObject();
            encoded = entry != NULL && cJSON_AddNumberToObject(entry, "id", item->id) != NULL &&
                      cJSON_AddNumberToObject(entry, "minuteOfDay", item->minute_of_day) != NULL &&
                      cJSON_AddBoolToObject(entry, "enabled", item->enabled) != NULL &&
                      cJSON_AddStringToObject(entry, "label", item->label) != NULL &&
                      cJSON_AddItemToArray(items, entry);
            if (!encoded) {
                cJSON_Delete(entry);
            }
        }
        if (encoded) {
            response = cJSON_PrintUnformatted(snapshot);
        }
        cJSON_Delete(snapshot);
        reason = response == NULL ? "RESOURCE_BUSY" : "OK";
    } else if (strcmp(http_request->uri, "/api/v1/alarms/clock") == 0) {
        const cJSON *seconds = cJSON_GetObjectItemCaseSensitive(root, "unixSeconds");
        const cJSON *offset = cJSON_GetObjectItemCaseSensitive(root, "utcOffsetMinutes");
        if (cJSON_GetArraySize(root) == 2 && cJSON_IsNumber(seconds) && cJSON_IsNumber(offset) &&
            seconds->valuedouble >= (double)COMPANION_S3_ALARM_MIN_UNIX_SECONDS &&
            seconds->valuedouble < (double)COMPANION_S3_ALARM_MAX_UNIX_SECONDS &&
            offset->valuedouble >= -720.0 && offset->valuedouble <= 840.0 &&
            (double)(int64_t)seconds->valuedouble == seconds->valuedouble &&
            (double)(int)offset->valuedouble == offset->valuedouble &&
            companion_s3_alarm_set_clock(service, (int64_t)seconds->valuedouble,
                                         (int)offset->valuedouble, now_ms)) {
            synced_unix_ms = (int64_t)seconds->valuedouble * 1000LL;
            synced_mono_ms = now_ms;
            clock_updated = true;
            reason = "OK";
        }
    } else if (strcmp(http_request->uri, "/api/v1/alarms/delete") == 0) {
        uint32_t id = 0U;
        if (cJSON_GetArraySize(root) == 1 && alarm_json_uint(root, "id", UINT32_MAX, &id)) {
            reason = companion_s3_alarm_remove(service, id);
        }
    } else if (strcmp(http_request->uri, "/api/v1/alarms/upsert") == 0) {
        companion_s3_alarm_item_t item = {0};
        uint32_t minute = 0U;
        const cJSON *label = cJSON_GetObjectItemCaseSensitive(root, "label");
        const cJSON *enabled = cJSON_GetObjectItemCaseSensitive(root, "enabled");
        if (cJSON_GetArraySize(root) == 4 && alarm_json_uint(root, "id", UINT32_MAX, &item.id) &&
            alarm_json_uint(root, "minuteOfDay", 1439U, &minute) && cJSON_IsBool(enabled) &&
            cJSON_IsString(label) && strlen(label->valuestring) < sizeof(item.label)) {
            item.minute_of_day = (uint16_t)minute;
            item.enabled = cJSON_IsTrue(enabled);
            memcpy(item.label, label->valuestring, strlen(label->valuestring) + 1U);
            reason = companion_s3_alarm_upsert(service, &item);
        }
    }
    companion_s3_alarm_target_unlock();
    cJSON_Delete(root);
    if (clock_updated) {
        record_wall_clock_anchor(synced_unix_ms, synced_mono_ms);
    }
    if (response != NULL) {
        esp_err_t result = httpd_resp_set_type(http_request, "application/json");
        if (result == ESP_OK) {
            result = httpd_resp_set_hdr(http_request, "Cache-Control", "no-store");
        }
        if (result == ESP_OK) {
            result = httpd_resp_send(http_request, response, HTTPD_RESP_USE_STRLEN);
        }
        cJSON_free(response);
        return result;
    }
    const bool accepted = strcmp(reason, "OK") == 0;
    const char *status = accepted                                  ? "200 OK"
                         : strcmp(reason, "INVALID_REQUEST") == 0  ? "400 Bad Request"
                         : strcmp(reason, "CAPACITY_REACHED") == 0 ? "409 Conflict"
                                                                   : "503 Service Unavailable";
    return send_session_status(http_request, status, accepted ? "ACCEPTED" : "REJECTED", reason,
                               NULL);
}

static esp_err_t administrator_pairing_handler(httpd_req_t *http_request) {
    char code[COMPANION_S3_ADMINISTRATOR_PAIRING_CODE_CAPACITY] = {0};
    bool generated = false;
    esp_err_t response;

    if (http_request == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (http_request->content_len != 0 || server_context.administrator_pairing == NULL) {
        return send_session_status(
            http_request,
            server_context.administrator_pairing == NULL ? "503 Service Unavailable"
                                                         : "400 Bad Request",
            "REJECTED",
            server_context.administrator_pairing == NULL ? "SESSION_BOOTSTRAP_UNAVAILABLE"
                                                         : "INVALID_REQUEST",
            NULL);
    }
    if (!companion_s3_administrator_pairing_begin(server_context.administrator_pairing,
                                                  (uint32_t)(esp_timer_get_time() / 1000LL), code,
                                                  sizeof(code), &generated)) {
        return send_session_status(http_request, "429 Too Many Requests", "REJECTED",
                                   "PAIRING_LOCKED", NULL);
    }
    ESP_LOGW(TAG, "administrator pairing code=%s channel=serial-only state=%s", code,
             generated ? "generated" : "active");
    clear_secret_buffer(code, sizeof(code));
    response = send_session_status(http_request, "202 Accepted", "PENDING",
                                   "SERIAL_PAIRING_CODE_ISSUED", NULL);
    return response;
}

static esp_err_t chat_submit_handler(httpd_req_t *http_request) {
    char body[COMPANION_S3_LAN_HTTP_BODY_CAPACITY + 1U];
    size_t body_bytes = 0U;
    uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    uint32_t session_id;
    companion_s3_lan_http_request_t request = {0};
    companion_s3_lan_http_runtime_t *runtime;
    QueueHandle_t queue;
    SemaphoreHandle_t runtime_mutex;
    companion_s3_online_ai_runtime_request_t turn;
    companion_s3_online_ai_admission_reason_t admission;
    companion_s3_online_ai_target_service_t *service;
    const char *reason = "QUEUED";
    const char *status = "202 Accepted";
    bool queued = false;

    if (http_request == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!parse_session_id(http_request, &session_id)) {
        return send_chat_status(http_request, "401 Unauthorized", 0U, "REJECTED", "AUTH_REQUIRED");
    }
    if (!receive_lan_body(http_request, body, sizeof(body), &body_bytes) ||
        !companion_s3_lan_http_parse_body((const uint8_t *)body, body_bytes, &request)) {
        return send_chat_status(http_request, "400 Bad Request", 0U, "REJECTED", "INVALID_REQUEST");
    }
    request.session_id = session_id;
    request.now_ms = now_ms;
    request.deadline_ms = now_ms + COMPANION_S3_LAN_HTTP_INTENT_LIFETIME_MS;
    if (!runtime_lock(&runtime, &queue, &runtime_mutex, false)) {
        return send_chat_status(http_request, "503 Service Unavailable", request.request_id,
                                "REJECTED", "RESOURCE_BUSY");
    }
    (void)queue;
    if (session_is_current(runtime, session_id, now_ms) &&
        runtime->policy.role == COMPANION_ROLE_MEMBER &&
        (server_context.session_permissions & COMPANION_S3_MEMBER_PERM_CHAT) == 0U) {
        if (!release_runtime_and_state(runtime_mutex)) {
            return ESP_FAIL;
        }
        return send_chat_status(http_request, "403 Forbidden", request.request_id, "REJECTED",
                                "PERMISSION_DENIED");
    }
    service = server_context.online_ai_service;
    admission = service == NULL
                    ? COMPANION_S3_ONLINE_AI_ADMISSION_OFFLINE
                    : companion_s3_online_ai_admit_lan_text(runtime, &request, now_ms, &turn);
    if (service == NULL || !companion_s3_online_ai_target_service_is_ready(service)) {
        status = "503 Service Unavailable";
        reason = "ONLINE_AI_UNAVAILABLE";
    } else if (admission == COMPANION_S3_ONLINE_AI_ADMISSION_AUTH_REQUIRED) {
        status = "401 Unauthorized";
        reason = "AUTH_REQUIRED";
    } else if (admission == COMPANION_S3_ONLINE_AI_ADMISSION_OFFLINE) {
        status = "503 Service Unavailable";
        reason = "OFFLINE";
    } else if (admission != COMPANION_S3_ONLINE_AI_ADMISSION_OK ||
               request.request_id <= server_context.last_admitted_request_id) {
        status = "400 Bad Request";
        reason = admission == COMPANION_S3_ONLINE_AI_ADMISSION_OK ? "DUPLICATE_REQUEST"
                                                                  : "INVALID_REQUEST";
    } else if (!companion_s3_online_ai_target_service_submit(service, &turn)) {
        status = "503 Service Unavailable";
        reason = "RESOURCE_BUSY";
    } else {
        server_context.last_admitted_request_id = request.request_id;
        queued = true;
    }
    if (!release_runtime_and_state(runtime_mutex)) {
        return ESP_FAIL;
    }
    return send_chat_status(http_request, status, request.request_id,
                            queued ? "QUEUED" : "REJECTED", reason);
}

static esp_err_t chat_result_handler(httpd_req_t *http_request) {
    uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    uint32_t session_id;
    uint32_t request_id;
    companion_s3_lan_http_runtime_t *runtime;
    QueueHandle_t queue;
    SemaphoreHandle_t runtime_mutex;
    companion_s3_online_ai_target_service_t *service;
    companion_s3_online_ai_runtime_reply_t reply;
    bool session_valid;
    bool reply_ready = false;

    if (http_request == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!parse_session_id(http_request, &session_id)) {
        return send_chat_status(http_request, "401 Unauthorized", 0U, "REJECTED", "AUTH_REQUIRED");
    }
    if (!parse_request_id_query(http_request, &request_id)) {
        return send_chat_status(http_request, "400 Bad Request", 0U, "REJECTED", "INVALID_REQUEST");
    }
    if (!runtime_lock(&runtime, &queue, &runtime_mutex, false)) {
        return send_chat_status(http_request, "503 Service Unavailable", request_id, "REJECTED",
                                "RESOURCE_BUSY");
    }
    (void)queue;
    session_valid = session_is_current(runtime, session_id, now_ms);
    const bool chat_denied =
        session_valid && runtime->policy.role == COMPANION_ROLE_MEMBER &&
        (server_context.session_permissions & COMPANION_S3_MEMBER_PERM_CHAT) == 0U;
    service = server_context.online_ai_service;
    if (session_valid && !chat_denied && service != NULL &&
        companion_s3_online_ai_target_service_is_ready(service)) {
        reply_ready = companion_s3_online_ai_target_service_take_reply(service, session_id,
                                                                       request_id, &reply);
    }
    if (!release_runtime_and_state(runtime_mutex)) {
        return ESP_FAIL;
    }
    if (!session_valid) {
        return send_chat_status(http_request, "401 Unauthorized", request_id, "REJECTED",
                                "AUTH_REQUIRED");
    }
    if (chat_denied) {
        return send_chat_status(http_request, "403 Forbidden", request_id, "REJECTED",
                                "PERMISSION_DENIED");
    }
    if (service == NULL || !companion_s3_online_ai_target_service_is_ready(service)) {
        return send_chat_status(http_request, "503 Service Unavailable", request_id, "REJECTED",
                                "ONLINE_AI_UNAVAILABLE");
    }
    if (!reply_ready) {
        /* Absence is intentionally indistinguishable from a different
         * session's request. This avoids an authenticated session becoming a
         * request-ID oracle for another conversation. */
        return send_chat_status(http_request, "202 Accepted", request_id, "PENDING", "PENDING");
    }
    return send_chat_reply(http_request, &reply);
}

static esp_err_t send_photo_status(httpd_req_t *http_request, uint32_t request_id,
                                   const char *status, const char *reason) {
    return send_chat_status(http_request, status, request_id, "REJECTED", reason);
}

static const char *photo_policy_reason_name(const companion_s3_lan_http_runtime_t *runtime,
                                            companion_s3_remote_reason_t reason) {
    if (reason == COMPANION_S3_REMOTE_AUTH_REQUIRED) {
        return "AUTH_REQUIRED";
    }
    if (reason == COMPANION_S3_REMOTE_PRIVACY_REQUIRED && runtime != NULL) {
        if (runtime->privacy.camera == COMPANION_S3_PRIVACY_UNKNOWN) {
            return "PRIVACY_UNKNOWN";
        }
        if (runtime->privacy.camera == COMPANION_S3_PRIVACY_DISABLED) {
            return "PRIVACY_DISABLED";
        }
        if (!runtime->privacy.camera_scope) {
            return "SCOPE_REQUIRED";
        }
    }
    if (reason == COMPANION_S3_REMOTE_ROLE_REJECTED) {
        return "ROLE_REJECTED";
    }
    return "INVALID_REQUEST";
}

static const char *photo_policy_status(const companion_s3_lan_http_runtime_t *runtime,
                                       companion_s3_remote_reason_t reason) {
    if (reason == COMPANION_S3_REMOTE_AUTH_REQUIRED) {
        return "401 Unauthorized";
    }
    if (reason == COMPANION_S3_REMOTE_PRIVACY_REQUIRED ||
        reason == COMPANION_S3_REMOTE_ROLE_REJECTED) {
        return "403 Forbidden";
    }
    (void)runtime;
    return "400 Bad Request";
}

static esp_err_t photo_handler_owned(httpd_req_t *http_request) {
    const uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    uint32_t session_id;
    uint32_t request_id;
    companion_s3_lan_http_runtime_t *runtime;
    QueueHandle_t queue;
    SemaphoreHandle_t runtime_mutex;
    companion_s3_lan_http_runtime_t snapshot;
    companion_s3_remote_policy_request_t policy_request;
    companion_s3_remote_policy_result_t policy_result;
    companion_s3_remote_policy_state_t admitted_policy = {0};
    companion_s3_pwa_photo_request_t photo_request;
    companion_s3_pwa_photo_result_t photo_result;
    companion_s3_scheduler_result_t scheduler_result;
    size_t frame_length = 0U;
    const char *face_result = NULL;
    const char *error_status;
    const char *error_reason;
    esp_err_t response_status;

    if (http_request == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!parse_session_id(http_request, &session_id)) {
        return send_photo_status(http_request, 0U, "401 Unauthorized", "AUTH_REQUIRED");
    }
    if (!parse_request_id_query(http_request, &request_id)) {
        return send_photo_status(http_request, 0U, "400 Bad Request", "INVALID_REQUEST");
    }
    if (!runtime_lock(&runtime, &queue, &runtime_mutex, false)) {
        return send_photo_status(http_request, request_id, "503 Service Unavailable",
                                 "RESOURCE_BUSY");
    }
    (void)queue;
    if (session_is_current(runtime, session_id, now_ms) &&
        runtime->policy.role == COMPANION_ROLE_MEMBER &&
        (server_context.session_permissions & COMPANION_S3_MEMBER_PERM_PHOTO) == 0U) {
        if (!release_runtime_and_state(runtime_mutex)) {
            return ESP_FAIL;
        }
        return send_photo_status(http_request, request_id, "403 Forbidden", "PERMISSION_DENIED");
    }
    clear_photo_buffer();
    snapshot = *runtime;
    policy_request = (companion_s3_remote_policy_request_t){
        .entry =
            {
                .channel = COMPANION_S3_REMOTE_CHANNEL_LAN_PWA,
                .action = COMPANION_S3_REMOTE_ACTION_CURRENT_PHOTO,
                .role = runtime->policy.role,
                .authenticated = session_is_current(runtime, session_id, now_ms),
                .request_id = request_id,
                .intent = COMPANION_INTENT_PHOTO_REQUEST,
                .capture_allowed =
                    companion_s3_capture_allowed(&runtime->privacy, COMPANION_S3_CAPTURE_CAMERA) ==
                    COMPANION_S3_CAPTURE_ALLOWED,
            },
        .now_ms = now_ms,
        .session_id = session_id,
    };
    policy_result = companion_s3_remote_policy_admit(&runtime->policy, &policy_request);
    if (!policy_result.accepted) {
        error_reason = photo_policy_reason_name(runtime, policy_result.reason);
        error_status = photo_policy_status(runtime, policy_result.reason);
        clear_photo_buffer();
        if (!release_runtime_and_state(runtime_mutex)) {
            return ESP_FAIL;
        }
        return send_photo_status(http_request, request_id, error_status, error_reason);
    }
    admitted_policy = runtime->policy;
    const bool aligned = http_request->method == HTTP_POST;
    if (aligned &&
        (runtime->policy.role != COMPANION_ROLE_ADMINISTRATOR || http_request->content_len != 0 ||
         server_context.aligned_face_provider == NULL)) {
        (void)release_runtime_and_state(runtime_mutex);
        return send_photo_status(http_request, request_id, "403 Forbidden", "ROLE_REJECTED");
    }
    if (runtime->active_request_id != 0U) {
        restore_photo_runtime_snapshot(runtime, &snapshot, &admitted_policy);
        clear_photo_buffer();
        if (!release_runtime_and_state(runtime_mutex)) {
            return ESP_FAIL;
        }
        return send_photo_status(http_request, request_id, "503 Service Unavailable",
                                 "RESOURCE_BUSY");
    }
    scheduler_result =
        companion_s3_scheduler_select(&runtime->scheduler, COMPANION_S3_MODE_REMOTE_OBSERVATION,
                                      COMPANION_S3_SERVICE_IMAGE_CAPTURE_OR_UPLOAD);
    if (!scheduler_result.accepted) {
        restore_photo_runtime_snapshot(runtime, &snapshot, &admitted_policy);
        clear_photo_buffer();
        if (!release_runtime_and_state(runtime_mutex)) {
            return ESP_FAIL;
        }
        return send_photo_status(http_request, request_id, "503 Service Unavailable",
                                 "RESOURCE_BUSY");
    }
    runtime->active_request_id = request_id;
    photo_request = (companion_s3_pwa_photo_request_t){
        .authenticated = session_is_current(runtime, session_id, now_ms),
        .physical_camera_state = runtime->privacy.camera,
        .camera_scope = runtime->privacy.camera_scope,
        .authorization_age_ms = now_ms - runtime->policy.session_started_ms,
        .session_id = session_id,
        .request_id = request_id,
    };
    const char *alignment_reason = "CAPTURE_FAILED";
    if (aligned) {
        const bool ready = server_context.aligned_face_provider(
            server_context.aligned_face_context, session_id, request_id, photo_buffer,
            sizeof(photo_buffer), &frame_length, &alignment_reason);
        photo_result = (companion_s3_pwa_photo_result_t){
            .accepted = ready && frame_length > 0U && frame_length <= sizeof(photo_buffer),
            .reason = ready ? COMPANION_S3_PWA_PHOTO_OK : COMPANION_S3_PWA_PHOTO_CAPTURE_FAILED,
            .frame_length = frame_length};
    } else {
        photo_result = companion_s3_pwa_photo_capture(
            &photo_request, server_context.photo_provider, server_context.photo_provider_context,
            photo_buffer, sizeof(photo_buffer), &frame_length);
    }
    if (!photo_result.accepted) {
        restore_photo_runtime_snapshot(runtime, &snapshot, &admitted_policy);
        error_reason = companion_s3_pwa_photo_reason_name(photo_result.reason);
        error_status = companion_s3_pwa_photo_http_status(photo_result.reason);
        if (aligned) {
            error_status = "422 Unprocessable Entity";
            error_reason = alignment_reason;
        }
        clear_photo_buffer();
        if (!release_runtime_and_state(runtime_mutex)) {
            return ESP_FAIL;
        }
        return send_photo_status(http_request, request_id, error_status, error_reason);
    }
    if (!companion_s3_lan_http_runtime_release(runtime, request_id)) {
        restore_photo_runtime_snapshot(runtime, &snapshot, &admitted_policy);
        clear_photo_buffer();
        if (!release_runtime_and_state(runtime_mutex)) {
            return ESP_FAIL;
        }
        return send_photo_status(http_request, request_id, "503 Service Unavailable",
                                 "RESOURCE_BUSY");
    }
    if (server_context.face_observer != NULL) {
        face_result = server_context.face_observer(server_context.face_observer_context,
                                                   photo_buffer, frame_length);
    }
    if (httpd_resp_set_status(http_request, "200 OK") != ESP_OK ||
        httpd_resp_set_type(http_request, "image/jpeg") != ESP_OK ||
        httpd_resp_set_hdr(http_request, "Cache-Control", "no-store") != ESP_OK ||
        (face_result != NULL &&
         httpd_resp_set_hdr(http_request, "X-Companion-Face-Result", face_result) != ESP_OK)) {
        clear_photo_buffer();
        (void)release_runtime_and_state(runtime_mutex);
        return ESP_FAIL;
    }
    if (!release_runtime_and_state(runtime_mutex)) {
        clear_photo_buffer();
        return ESP_FAIL;
    }
    response_status =
        httpd_resp_send(http_request, (const char *)photo_buffer, (ssize_t)frame_length);
    clear_photo_buffer();
    return response_status;
}

static bool face_operation_uri(const char *uri, const char *path) {
    const size_t length = strlen(path);
    return strncmp(uri, path, length) == 0 && (uri[length] == '\0' || uri[length] == '?');
}

/* The outer photo owner holds the media lease, including receive and response.
 * No caller may
 * supply a filesystem path, a template ID or a claimed role. */
static esp_err_t face_operation_owned(httpd_req_t *request) {
    uint32_t session_id, request_id = 0U, generation;
    companion_s3_lan_http_runtime_t *runtime;
    QueueHandle_t queue;
    SemaphoreHandle_t mutex;
    companion_s3_session_grant_t grant = {0};
    const bool enroll = face_operation_uri(request->uri, COMPANION_S3_LAN_HTTP_ENROLL_FACE_URI);
    if (request->method != HTTP_POST || !parse_request_id_query(request, &request_id)) {
        return send_photo_status(request, request_id, "400 Bad Request", "INVALID_REQUEST");
    }
    if (!parse_session_id(request, &session_id)) {
        return send_photo_status(request, request_id, "401 Unauthorized", "AUTH_REQUIRED");
    }
    if (request->content_len < 4 || (size_t)request->content_len > sizeof(photo_buffer)) {
        return send_photo_status(request, request_id, "413 Payload Too Large", "JPEG_BOUNDS");
    }
    if (!runtime_lock(&runtime, &queue, &mutex, false)) {
        return send_photo_status(request, request_id, "503 Service Unavailable", "RESOURCE_BUSY");
    }
    (void)queue;
    const bool authorized = current_session_grant(
        runtime, session_id, (uint32_t)(esp_timer_get_time() / 1000LL), true, &grant);
    const bool available =
        runtime->active_request_id == 0U && server_context.face_operation != NULL;
    generation = runtime->admission_generation;
    if (!release_runtime_and_state(mutex)) {
        return ESP_FAIL;
    }
    if (!authorized || !available) {
        return send_photo_status(request, request_id,
                                 authorized ? "503 Service Unavailable" : "401 Unauthorized",
                                 authorized ? "RESOURCE_BUSY" : "AUTH_REQUIRED");
    }
    clear_photo_buffer();
    size_t received = 0U;
    while (received < (size_t)request->content_len) {
        const size_t remaining = (size_t)request->content_len - received;
        const int bytes = httpd_req_recv(request, (char *)photo_buffer + received, remaining);
        if (bytes <= 0 || (size_t)bytes > remaining || atomic_load(&server_context.stopping)) {
            clear_photo_buffer();
            return send_photo_status(request, request_id, "400 Bad Request", "JPEG_INCOMPLETE");
        }
        received += (size_t)bytes;
    }
    if (photo_buffer[0] != 0xFFU || photo_buffer[1] != 0xD8U) {
        clear_photo_buffer();
        return send_photo_status(request, request_id, "400 Bad Request", "INVALID_JPEG");
    }
    if (!runtime_lock(&runtime, &queue, &mutex, false)) {
        clear_photo_buffer();
        return send_photo_status(request, request_id, "503 Service Unavailable", "RESOURCE_BUSY");
    }
    if (runtime->admission_generation != generation || runtime->active_request_id != 0U ||
        !current_session_grant(runtime, session_id, (uint32_t)(esp_timer_get_time() / 1000LL), true,
                               &grant)) {
        clear_photo_buffer();
        (void)release_runtime_and_state(mutex);
        return send_photo_status(request, request_id, "401 Unauthorized", "AUTH_REQUIRED");
    }
    /* Match the existing synchronous photo observer ownership. Authentication
     * and runtime
     * mutations remain serialized until the operation completes. */
    companion_s3_face_result_t result = {0};
    const bool processed = server_context.face_operation(server_context.face_operation_context,
                                                         enroll, photo_buffer, received, &result);
    clear_photo_buffer();
    if (!release_runtime_and_state(mutex)) {
        return ESP_FAIL;
    }
    const char *state = "UNKNOWN", *reason = "NO_MATCH", *status = "200 OK";
    if (!processed) {
        state = "REJECTED";
        reason =
            result.kind == COMPANION_S3_FACE_RESULT_STORAGE_ERROR ? "STORAGE_ERROR" : "MODEL_ERROR";
        status = "503 Service Unavailable";
    } else if (enroll && result.kind == COMPANION_S3_FACE_RESULT_ENROLLED) {
        state = "ENROLLED";
        reason = "OK";
        status = "201 Created";
    } else if (!enroll && result.kind == COMPANION_S3_FACE_RESULT_RECOGNIZED) {
        state = "RECOGNIZED";
        reason = "OK";
    } else {
        switch (result.kind) {
        case COMPANION_S3_FACE_RESULT_ALREADY_ENROLLED:
            reason = "ALREADY_ENROLLED";
            break;
        case COMPANION_S3_FACE_RESULT_NO_ENROLLMENTS:
            reason = "NO_ENROLLMENTS";
            break;
        case COMPANION_S3_FACE_RESULT_NO_FACE:
            reason = "NO_FACE";
            break;
        case COMPANION_S3_FACE_RESULT_MULTIPLE_FACES:
            reason = "MULTIPLE_FACES";
            break;
        case COMPANION_S3_FACE_RESULT_LOW_QUALITY:
            reason = "LOW_QUALITY";
            break;
        default:
            break;
        }
        if (enroll) {
            state = "REJECTED";
            status = "422 Unprocessable Entity";
        }
    }
    char response[256];
    const bool identified = strcmp(state, "ENROLLED") == 0 || strcmp(state, "RECOGNIZED") == 0;
    const int similarity = result.similarity >= -1.0f && result.similarity <= 1.0f
                               ? (int)(result.similarity * 1000.0f)
                               : 0;
    const int length =
        snprintf(response, sizeof(response),
                 "{\"schemaVersion\":1,\"requestId\":%lu,\"state\":\"%s\",\"reason\":\"%s\","
                 "\"templateId\":%u,\"faces\":%u,\"elapsedMs\":%lu,\"similarityPermille\":%d}",
                 (unsigned long)request_id, state, reason, identified ? result.profile_id : 0U,
                 result.face_count, (unsigned long)result.elapsed_ms, similarity);
    if (length <= 0 || (size_t)length >= sizeof(response) ||
        httpd_resp_set_status(request, status) != ESP_OK ||
        httpd_resp_set_type(request, "application/json") != ESP_OK ||
        httpd_resp_set_hdr(request, "Cache-Control", "no-store") != ESP_OK) {
        return ESP_FAIL;
    }
    return httpd_resp_send(request, response, length);
}

static esp_err_t photo_handler(httpd_req_t *http_request) {
    esp_err_t status;

    if (!lock_state_gate()) {
        return send_photo_status(http_request, 0U, "503 Service Unavailable", "RESOURCE_BUSY");
    }
    if (server_context.stopping || server_context.quarantined || !acquire_media()) {
        (void)unlock_state_gate_or_quarantine();
        return send_photo_status(http_request, 0U, "503 Service Unavailable", "RESOURCE_BUSY");
    }
    if (!unlock_state_gate_or_quarantine()) {
        release_media();
        return ESP_FAIL;
    }
    if (server_context.stopping) {
        release_media();
        return send_photo_status(http_request, 0U, "503 Service Unavailable", "RESOURCE_BUSY");
    }
    status = face_operation_uri(http_request->uri, COMPANION_S3_LAN_HTTP_ENROLL_FACE_URI) ||
                     face_operation_uri(http_request->uri, COMPANION_S3_LAN_HTTP_RECOGNIZE_FACE_URI)
                 ? face_operation_owned(http_request)
                 : photo_handler_owned(http_request);
    release_media();
    return status;
}

/* The async worker owns the media lease through camera and request cleanup.
 * Runtime state is
 * locked per frame; socket writes do not hold that lock. */
static esp_err_t video_handler_owned(httpd_req_t *http_request) {
    uint32_t session_id;
    uint32_t request_id = 0U;
    uint32_t requested_fps;
    uint32_t requested_frames;
    uint32_t admission_generation;
    uint32_t now_ms;
    companion_s3_lan_http_runtime_t *runtime;
    QueueHandle_t queue;
    SemaphoreHandle_t runtime_mutex;
    companion_s3_remote_policy_request_t policy_request;
    companion_s3_remote_policy_result_t policy_result;
    companion_s3_remote_policy_state_t policy_snapshot;
    companion_s3_scheduler_result_t scheduler_result;
    companion_lan_video_stream_session_t stream_session = {0};
    companion_s3_video_options_t options;
    uint64_t capture_us = 0U;
    uint64_t send_us = 0U;
    uint32_t capture_max_us = 0U;
    uint32_t send_max_us = 0U;
    companion_s3_pwa_photo_request_t photo_request;
    char frame_header[768];
    const size_t guided_path_length = sizeof(COMPANION_S3_LAN_HTTP_GUIDED_FACE_URI) - 1U;
    bool guided = false, guided_captured = false;
    companion_face_capture_gate_t face_gate = {0};
    uint32_t guided_started_ms = 0U;
    bool response_started = false;
    bool stream_ok = false;
    bool camera_started = false;
    bool camera_attempted = false;

    if (http_request == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    guided = strncmp(http_request->uri, COMPANION_S3_LAN_HTTP_GUIDED_FACE_URI,
                     guided_path_length) == 0 &&
             (http_request->uri[guided_path_length] == '?' ||
              http_request->uri[guided_path_length] == '\0');
    if (!parse_session_id(http_request, &session_id) ||
        !parse_request_id_query(http_request, &request_id) ||
        !parse_video_query(http_request, &requested_fps, &requested_frames, &options)) {
        return send_photo_status(http_request, request_id, "400 Bad Request", "INVALID_REQUEST");
    }
    if (!runtime_lock(&runtime, &queue, &runtime_mutex, false)) {
        return send_photo_status(http_request, request_id, "503 Service Unavailable",
                                 "RESOURCE_BUSY");
    }
    (void)queue;
    now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    clear_photo_buffer();
    policy_snapshot = runtime->policy;
    admission_generation = runtime->admission_generation;
    if (!session_is_current(runtime, session_id, now_ms)) {
        (void)release_runtime_and_state(runtime_mutex);
        return send_photo_status(http_request, request_id, "401 Unauthorized", "AUTH_REQUIRED");
    }
    /* A single-photo grant must never start a video session, even for one frame. */
    if (!companion_s3_video_role_allowed(runtime->policy.role)) {
        (void)release_runtime_and_state(runtime_mutex);
        return send_photo_status(http_request, request_id, "403 Forbidden", "ROLE_REJECTED");
    }
    if (guided && (server_context.face_assessor == NULL || requested_frames != 0U ||
                   requested_fps > 2U || options.width != 640U || options.quality != 10U)) {
        (void)release_runtime_and_state(runtime_mutex);
        return send_photo_status(http_request, request_id, "400 Bad Request",
                                 "GUIDED_CAPTURE_BOUNDS");
    }
    guided_started_ms = now_ms;
    if (!companion_s3_video_session_start(&stream_session, requested_fps, requested_frames,
                                          request_id, runtime->policy.role, now_ms)) {
        (void)release_runtime_and_state(runtime_mutex);
        return send_photo_status(http_request, request_id, "400 Bad Request", "STREAM_BOUNDS");
    }
    policy_request = (companion_s3_remote_policy_request_t){
        .entry =
            {
                .channel = COMPANION_S3_REMOTE_CHANNEL_LAN_PWA,
                .action = COMPANION_S3_REMOTE_ACTION_CURRENT_PHOTO,
                .role = runtime->policy.role,
                .authenticated = session_is_current(runtime, session_id, now_ms),
                .request_id = request_id,
                .intent = COMPANION_INTENT_PHOTO_REQUEST,
                .capture_allowed =
                    companion_s3_capture_allowed(&runtime->privacy, COMPANION_S3_CAPTURE_CAMERA) ==
                    COMPANION_S3_CAPTURE_ALLOWED,
            },
        .now_ms = now_ms,
        .session_id = session_id,
    };
    policy_result = companion_s3_remote_policy_admit(&runtime->policy, &policy_request);
    if (!policy_result.accepted) {
        const char *reason = photo_policy_reason_name(runtime, policy_result.reason);
        const char *status = photo_policy_status(runtime, policy_result.reason);
        clear_photo_buffer();
        (void)release_runtime_and_state(runtime_mutex);
        return send_photo_status(http_request, request_id, status, reason);
    }
    if (runtime->active_request_id != 0U) {
        runtime->policy = policy_snapshot;
        clear_photo_buffer();
        (void)release_runtime_and_state(runtime_mutex);
        return send_photo_status(http_request, request_id, "503 Service Unavailable",
                                 "RESOURCE_BUSY");
    }
    scheduler_result =
        companion_s3_scheduler_select(&runtime->scheduler, COMPANION_S3_MODE_REMOTE_OBSERVATION,
                                      COMPANION_S3_SERVICE_IMAGE_CAPTURE_OR_UPLOAD);
    if (!scheduler_result.accepted) {
        runtime->policy = policy_snapshot;
        clear_photo_buffer();
        (void)release_runtime_and_state(runtime_mutex);
        return send_photo_status(http_request, request_id, "503 Service Unavailable",
                                 "RESOURCE_BUSY");
    }
    runtime->active_request_id = request_id;
    if (httpd_resp_set_status(http_request, "200 OK") != ESP_OK ||
        httpd_resp_set_type(http_request, "multipart/x-mixed-replace; boundary=companion-frame") !=
            ESP_OK ||
        httpd_resp_set_hdr(http_request, "Cache-Control", "no-store") != ESP_OK) {
        (void)companion_s3_lan_http_runtime_release(runtime, request_id);
        runtime->policy = policy_snapshot;
        clear_photo_buffer();
        (void)release_runtime_and_state(runtime_mutex);
        return ESP_FAIL;
    }
    response_started = true;
    if (!release_runtime_and_state(runtime_mutex)) {
        return ESP_FAIL;
    }
    while (!companion_lan_video_stream_session_finished(&stream_session)) {
        companion_s3_pwa_photo_result_t photo_result;
        uint32_t frame_request_id;
        size_t frame_length;
        int frame_header_length;
        companion_face_capture_sample_t face_sample = {0};
        companion_face_capture_reason_t face_reason = COMPANION_FACE_CAPTURE_MODEL_ERROR;
        bool guided_timeout = false;

        now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
        if (guided && now_ms - guided_started_ms >= 30000U) {
            break;
        }
        if (atomic_load(&server_context.stopping) || server_context.quarantined) {
            break;
        }
        if (!companion_lan_video_stream_session_due(&stream_session, now_ms)) {
            vTaskDelay(1U);
            continue;
        }
        if (!runtime_lock(&runtime, &queue, &runtime_mutex, false)) {
            vTaskDelay(1U);
            continue;
        }
        (void)queue;
        if (runtime->active_request_id != request_id ||
            runtime->admission_generation != admission_generation ||
            !session_is_current(runtime, session_id, now_ms) ||
            runtime->privacy.camera != COMPANION_S3_PRIVACY_ENABLED ||
            !runtime->privacy.camera_scope || server_context.video_capture == NULL) {
            (void)release_runtime_and_state(runtime_mutex);
            break;
        }
        frame_request_id = request_id + stream_session.frames_sent;
        if (frame_request_id == 0U) {
            (void)release_runtime_and_state(runtime_mutex);
            break;
        }
        photo_request = (companion_s3_pwa_photo_request_t){
            .authenticated = true,
            .physical_camera_state = runtime->privacy.camera,
            .camera_scope = runtime->privacy.camera_scope,
            .authorization_age_ms = now_ms - runtime->policy.session_started_ms,
            .session_id = session_id,
            .request_id = frame_request_id,
        };
        frame_length = 0U;
        const companion_s3_privacy_context_t privacy_snapshot = runtime->privacy;
        if (!release_runtime_and_state(runtime_mutex)) {
            break;
        }
        if (!camera_started) {
            camera_attempted = true;
            camera_started = server_context.video_begin(server_context.video_context,
                                                        &privacy_snapshot, &options);
            if (!camera_started) {
                break;
            }
            /* Recheck admission after potentially slow driver initialization. */
            continue;
        }
        /* The media lease owns the driver and buffer. Keep frame acquisition
         * outside the
         * runtime gate so privacy/control requests can proceed. */
        const int64_t capture_started_us = esp_timer_get_time();
        if (guided) {
            const bool captured = server_context.video_capture(
                server_context.video_context, session_id, frame_request_id, photo_buffer,
                sizeof(photo_buffer), &frame_length);
            photo_result = (companion_s3_pwa_photo_result_t){
                .accepted = captured,
                .reason =
                    captured ? COMPANION_S3_PWA_PHOTO_OK : COMPANION_S3_PWA_PHOTO_CAPTURE_FAILED,
                .frame_length = frame_length};
        } else {
            photo_result = companion_s3_pwa_photo_capture(
                &photo_request, server_context.video_capture, server_context.video_context,
                photo_buffer, sizeof(photo_buffer), &frame_length);
        }
        const uint32_t capture_elapsed_us = (uint32_t)(esp_timer_get_time() - capture_started_us);
        capture_us += capture_elapsed_us;
        if (capture_elapsed_us > capture_max_us) {
            capture_max_us = capture_elapsed_us;
        }
        if (!photo_result.accepted || frame_length == 0U || frame_length > sizeof(photo_buffer)) {
            clear_photo_buffer();
            break;
        }
        if (guided) {
            const bool assessed = server_context.face_assessor(
                server_context.face_assessor_context, photo_buffer, frame_length, &face_sample);
            const uint32_t assessed_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
            if (assessed) {
                face_reason = companion_face_capture_step(&face_gate, &face_sample, assessed_ms);
            } else {
                face_gate.consecutive = 0;
            }
            guided_timeout = assessed_ms - guided_started_ms >= 30000U;
            guided_captured = !guided_timeout && face_reason == COMPANION_FACE_CAPTURE_READY;
        }
        if (!runtime_lock(&runtime, &queue, &runtime_mutex, false)) {
            clear_photo_buffer();
            vTaskDelay(1U);
            continue;
        }
        if (runtime->admission_generation != admission_generation ||
            runtime->active_request_id != request_id ||
            !session_is_current(runtime, session_id, (uint32_t)(esp_timer_get_time() / 1000LL))) {
            clear_photo_buffer();
            (void)release_runtime_and_state(runtime_mutex);
            break;
        }
        if (!release_runtime_and_state(runtime_mutex)) {
            clear_photo_buffer();
            break;
        }
        const int64_t send_started_us = esp_timer_get_time();
        if (guided) {
            frame_header_length =
                snprintf(frame_header, sizeof(frame_header),
                         "--companion-frame\r\nContent-Type: image/jpeg\r\nContent-Length: %lu\r\n"
                         "X-Face-State: %s\r\nX-Face-Count: %u\r\nX-Face-Box: %d,%d,%d,%d\r\n"
                         "X-Face-Points: %d,%d,%d,%d,%d,%d,%d,%d,%d,%d\r\nX-Face-Landmarks: %u\r\n"
                         "X-Face-Size: %u,%u\r\nX-Face-Light: %u\r\nX-Face-Detail: "
                         "%u\r\nX-Face-Stable: %u\r\n\r\n",
                         (unsigned long)frame_length,
                         guided_timeout ? "ALIGNMENT_TIMEOUT"
                                        : companion_face_capture_reason_name(face_reason),
                         face_sample.faces, face_sample.box[0], face_sample.box[1],
                         face_sample.box[2], face_sample.box[3], face_sample.points[0],
                         face_sample.points[1], face_sample.points[2], face_sample.points[3],
                         face_sample.points[4], face_sample.points[5], face_sample.points[6],
                         face_sample.points[7], face_sample.points[8], face_sample.points[9],
                         face_sample.landmarks ? 1U : 0U, face_sample.width, face_sample.height,
                         face_sample.luminance, face_sample.detail, face_gate.consecutive);
        } else {
            frame_header_length = snprintf(
                frame_header, sizeof(frame_header),
                "--companion-frame\r\nContent-Type: image/jpeg\r\nContent-Length: %lu\r\n\r\n",
                (unsigned long)frame_length);
        }
        if (frame_header_length <= 0 || (size_t)frame_header_length >= sizeof(frame_header) ||
            httpd_resp_send_chunk(http_request, frame_header, frame_header_length) != ESP_OK ||
            httpd_resp_send_chunk(http_request, (const char *)photo_buffer,
                                  (ssize_t)frame_length) != ESP_OK ||
            httpd_resp_send_chunk(http_request, "\r\n", 2) != ESP_OK) {
            clear_photo_buffer();
            break;
        }
        clear_photo_buffer();
        const uint32_t send_elapsed_us = (uint32_t)(esp_timer_get_time() - send_started_us);
        send_us += send_elapsed_us;
        if (send_elapsed_us > send_max_us) {
            send_max_us = send_elapsed_us;
        }
        if (!companion_lan_video_stream_session_mark_frame(&stream_session, now_ms)) {
            break;
        }
        if (guided && (guided_captured || guided_timeout)) {
            break;
        }
        if (!companion_lan_video_stream_session_finished(&stream_session)) {
            const uint32_t completed_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
            if ((int32_t)(completed_ms - stream_session.next_due_ms) >= 0) {
                stream_session.next_due_ms = completed_ms;
            }
            vTaskDelay(1U);
        }
    }
    stream_ok =
        guided ? guided_captured : companion_lan_video_stream_session_finished(&stream_session);
    ESP_LOGI(TAG,
             "video timing width=%u quality=%u fps=%lu frames=%lu capture_us=%llu "
             "capture_max_us=%lu send_us=%llu send_max_us=%lu",
             (unsigned)options.width, (unsigned)options.quality, (unsigned long)requested_fps,
             (unsigned long)stream_session.frames_sent, (unsigned long long)capture_us,
             (unsigned long)capture_max_us, (unsigned long long)send_us,
             (unsigned long)send_max_us);
    if (camera_attempted && !server_context.video_end(server_context.video_context)) {
        atomic_store(&server_context.stopping, true);
        stream_ok = false;
    }
    const TickType_t cleanup_started = xTaskGetTickCount();
    bool cleanup_locked = false;
    do {
        cleanup_locked = runtime_lock(&runtime, &queue, &runtime_mutex, true);
        if (cleanup_locked || server_context.quarantined ||
            atomic_load(&server_context.terminal_handoff_failure)) {
            break;
        }
        vTaskDelay(1U);
    } while (xTaskGetTickCount() - cleanup_started < pdMS_TO_TICKS(1000U));
    if (cleanup_locked) {
        (void)queue;
        clear_photo_buffer();
        if (stream_session.frames_sent == 0U &&
            runtime->admission_generation == admission_generation &&
            session_is_current(runtime, session_id, (uint32_t)(esp_timer_get_time() / 1000LL))) {
            runtime->policy = policy_snapshot;
        }
        if (runtime->active_request_id == request_id &&
            !companion_s3_lan_http_runtime_release(runtime, request_id)) {
            stream_ok = false;
        }
        if (!release_runtime_and_state(runtime_mutex)) {
            return ESP_FAIL;
        }
    } else {
        /* Reservation ownership is unresolved; refuse new admissions. */
        atomic_store(&server_context.stopping, true);
        stream_ok = false;
    }
    if (!response_started || httpd_resp_send_chunk(http_request, NULL, 0) != ESP_OK) {
        return ESP_FAIL;
    }
    return stream_ok ? ESP_OK : ESP_FAIL;
}

static void complete_video_request(httpd_req_t *request, esp_err_t result) {
    if (result != ESP_OK) {
        /* The async socket is still owned by IDF. Shut it down before handing
         * it back,
         * without closing/reusing the descriptor from this worker. */
        const int socket_fd = httpd_req_to_sockfd(request);
        if (socket_fd >= 0) {
            (void)shutdown(socket_fd, SHUT_RDWR);
        }
    }
    /* IDF frees the copy even when its control notification fails. */
    const esp_err_t completed = httpd_req_async_handler_complete(request);
    if (completed != ESP_OK) {
        atomic_store(&server_context.stopping, true);
    }
    release_media();
}

static void video_worker(void *argument) {
    httpd_req_t *request = argument;
    const esp_err_t result = video_handler_owned(request);
    clear_photo_buffer();
    ESP_LOGI(TAG, "video worker finished result=%s stack_free=%u", esp_err_to_name(result),
             (unsigned)uxTaskGetStackHighWaterMark(NULL));
    complete_video_request(request, result);
    vTaskDeleteWithCaps(NULL);
}

static esp_err_t video_handler(httpd_req_t *http_request) {
    httpd_req_t *async_request = NULL;
    if (!lock_state_gate()) {
        return send_photo_status(http_request, 0U, "503 Service Unavailable", "RESOURCE_BUSY");
    }
    if (server_context.stopping || server_context.quarantined || !acquire_media()) {
        (void)unlock_state_gate_or_quarantine();
        return send_photo_status(http_request, 0U, "503 Service Unavailable", "RESOURCE_BUSY");
    }
    if (httpd_req_async_handler_begin(http_request, &async_request) != ESP_OK) {
        release_media();
        (void)unlock_state_gate_or_quarantine();
        return send_photo_status(http_request, 0U, "503 Service Unavailable", "RESOURCE_BUSY");
    }
    if (!unlock_state_gate_or_quarantine()) {
        complete_video_request(async_request, ESP_FAIL);
        return ESP_FAIL;
    }
    if (xTaskCreateWithCaps(video_worker, "s3_video", 8192U, async_request, 4U, NULL,
                            MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS) {
        const esp_err_t result =
            send_photo_status(async_request, 0U, "503 Service Unavailable", "RESOURCE_BUSY");
        complete_video_request(async_request, result);
    }
    return ESP_OK;
}

static esp_err_t privacy_handler(httpd_req_t *http_request) {
    char body[128] = {0};
    uint32_t session_id;
    uint32_t now_ms;
    companion_s3_lan_http_runtime_t *runtime;
    companion_s3_lan_http_runtime_t snapshot;
    QueueHandle_t queue;
    SemaphoreHandle_t runtime_mutex;
    size_t received = 0U;
    bool enabled;
    bool accepted;

    if (http_request == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!parse_session_id(http_request, &session_id)) {
        return send_xiaozhi_status(http_request, "401 Unauthorized", "REJECTED", "AUTH_REQUIRED");
    }
    if (http_request->method != HTTP_POST ||
        !receive_lan_body(http_request, body, sizeof(body), &received) ||
        !companion_s3_lan_http_parse_camera_privacy((const uint8_t *)body, received, &enabled)) {
        return send_xiaozhi_status(http_request, "400 Bad Request", "REJECTED", "INVALID_REQUEST");
    }
    if (!runtime_lock(&runtime, &queue, &runtime_mutex, false)) {
        return send_xiaozhi_status(http_request, "503 Service Unavailable", "REJECTED",
                                   "RESOURCE_BUSY");
    }
    now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    snapshot = *runtime;
    accepted =
        companion_s3_lan_http_runtime_set_camera_privacy(runtime, session_id, now_ms, enabled);
    if (!accepted) {
        const char *reason = "ROLE_REJECTED";
        if (enabled && session_is_current(runtime, session_id, now_ms) &&
            runtime->policy.role == COMPANION_ROLE_ADMINISTRATOR) {
            const bool unknown = runtime->privacy.camera == COMPANION_S3_PRIVACY_UNKNOWN;
            reason = unknown ? "PRIVACY_UNKNOWN" : "PRIVACY_DISABLED";
        }
        (void)release_runtime_and_state(runtime_mutex);
        return send_xiaozhi_status(http_request, "403 Forbidden", "REJECTED", reason);
    }
    if (runtime->admission_generation != snapshot.admission_generation) {
        const lan_http_discard_result_t discard_result = discard_queued_intent(runtime, queue);
        if (!discard_result.success) {
            if (!discard_result.committed) {
                *runtime = snapshot;
            }
            accepted = false;
        }
    }
    if (!release_runtime_and_state(runtime_mutex)) {
        return ESP_FAIL;
    }
    return send_xiaozhi_status(
        http_request, accepted ? "200 OK" : "409 Conflict", accepted ? "ACCEPTED" : "REJECTED",
        accepted ? (enabled ? "CAMERA_ENABLED" : "CAMERA_DISABLED") : "PRIVACY_UPDATE_FAILED");
}

static esp_err_t intent_handler(httpd_req_t *http_request) {
    char body[COMPANION_S3_LAN_HTTP_BODY_CAPACITY + 1U];
    size_t received = 0U;
    uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    companion_s3_lan_http_request_t request = {0};
    companion_s3_lan_http_result_t result;
    companion_s3_lan_http_runtime_t snapshot;
    companion_s3_lan_http_runtime_t *runtime;
    QueueHandle_t queue;
    SemaphoreHandle_t runtime_mutex;
    pending_intent_t pending = {0};
    uint32_t session_id;
    companion_s3_remote_policy_state_t bridge_snapshot = {0};
    bool bridge_snapshot_valid = false;

    if (!parse_session_id(http_request, &session_id)) {
        result = rejected_result(0U, now_ms, COMPANION_S3_LAN_HTTP_AUTH_REQUIRED);
        return send_result(http_request, &result);
    }
    if (http_request->content_len == 0U ||
        http_request->content_len > COMPANION_S3_LAN_HTTP_BODY_CAPACITY) {
        result = rejected_result(0U, now_ms, COMPANION_S3_LAN_HTTP_INVALID_REQUEST);
        return send_result(http_request, &result);
    }
    while (received < http_request->content_len) {
        const int chunk =
            httpd_req_recv(http_request, &body[received], http_request->content_len - received);
        if (chunk <= 0) {
            result = rejected_result(0U, now_ms, COMPANION_S3_LAN_HTTP_INVALID_REQUEST);
            return send_result(http_request, &result);
        }
        received += (size_t)chunk;
    }
    if (!companion_s3_lan_http_parse_body((const uint8_t *)body, received, &request)) {
        result = rejected_result(0U, now_ms, COMPANION_S3_LAN_HTTP_INVALID_REQUEST);
        return send_result(http_request, &result);
    }
    request.now_ms = now_ms;
    request.deadline_ms = now_ms + COMPANION_S3_LAN_HTTP_INTENT_LIFETIME_MS;
    request.session_id = session_id;
    if (!runtime_lock(&runtime, &queue, &runtime_mutex, false)) {
        result = rejected_result(request.request_id, now_ms, COMPANION_S3_LAN_HTTP_RESOURCE_BUSY);
        return send_result(http_request, &result);
    }
    snapshot = *runtime;
    if (request.intent != COMPANION_INTENT_STOP &&
        session_is_current(runtime, session_id, now_ms) &&
        runtime->policy.role == COMPANION_ROLE_MEMBER &&
        (server_context.session_permissions & COMPANION_S3_MEMBER_PERM_MOTION) == 0U) {
        if (!release_runtime_and_state(runtime_mutex)) {
            return ESP_FAIL;
        }
        return send_xiaozhi_status(http_request, "403 Forbidden", "REJECTED", "PERMISSION_DENIED");
    }
    if (server_context.espclaw_bridge != NULL) {
        bridge_snapshot = server_context.espclaw_bridge->agent.policy;
        bridge_snapshot_valid = true;
        const companion_s3_espclaw_target_result_t bridge_result =
            companion_s3_espclaw_target_bridge_submit_pwa(
                server_context.espclaw_bridge, request.action, request.role, request.session_id,
                request.request_id, request.now_ms,
                companion_s3_capture_allowed(&runtime->privacy, COMPANION_S3_CAPTURE_CAMERA) ==
                    COMPANION_S3_CAPTURE_ALLOWED,
                request.intent);
        result = espclaw_lan_result(&request, now_ms, &bridge_result);
    } else if (uxQueueSpacesAvailable(queue) == 0U) {
        result = rejected_result(request.request_id, now_ms, COMPANION_S3_LAN_HTTP_RESOURCE_BUSY);
    } else {
        result = companion_s3_lan_http_runtime_process(runtime, &request, pending.frame,
                                                       sizeof(pending.frame));
        if (result.accepted) {
            /* Completion exposes request_id only, so accepted IDs are a
             * process-lifetime monotonic identity. Never admit an ID that an
             * old or duplicate completion could present after restart. */
            if (request.request_id <= server_context.last_admitted_request_id) {
                *runtime = snapshot;
                result = rejected_result(request.request_id, now_ms,
                                         COMPANION_S3_LAN_HTTP_INVALID_REQUEST);
            } else {
                server_context.last_admitted_request_id = request.request_id;
            }
        }
        if (result.accepted) {
            pending.request_id = request.request_id;
            pending.length = result.intent_frame_length;
            pending.reservation_required = result.reservation_required;
            pending.admission_generation = runtime->admission_generation;
            if (xQueueSend(queue, &pending, 0U) != pdTRUE) {
                *runtime = snapshot;
                result = rejected_result(request.request_id, now_ms,
                                         COMPANION_S3_LAN_HTTP_RESOURCE_BUSY);
            }
        }
    }
    if (!give_runtime_mutex(runtime_mutex)) {
        if (result.accepted) {
            /* Roll back the queue and scheduler transaction while this
             * handler still owns the serialized adapter operation. If the
             * queue itself cannot be rolled back, invalidate its admission
             * generation so a later take reports the ID for release instead
             * of forwarding work after an HTTP handoff failure. */
            const bool queue_rolled_back =
                rollback_admitted_intent(runtime, queue, &snapshot, request.request_id);
            if (queue_rolled_back && bridge_snapshot_valid) {
                restore_espclaw_policy(&bridge_snapshot);
            }
            if (!queue_rolled_back) {
                runtime->admission_generation =
                    next_admission_generation(runtime->admission_generation);
                if (!lock_recovery()) {
                    atomic_store(&server_context.stopping, true);
                    atomic_store(&server_context.quarantined, true);
                    (void)unlock_state_gate_or_quarantine();
                    return ESP_FAIL;
                }
                record_recovery_request(request.request_id, result.reservation_required);
                if (!unlock_recovery_or_quarantine()) {
                    (void)unlock_state_gate_or_quarantine();
                    return ESP_FAIL;
                }
            }
        }
        /* Publish quarantine only after the handler has finished its queue
         * rollback/recovery transaction. Stop can then safely use the direct
         * recovery boundary without racing this handler's queue ownership. */
        atomic_store(&server_context.stopping, true);
        atomic_store(&server_context.quarantined, true);
        if (!unlock_state_gate_or_quarantine()) {
            return ESP_FAIL;
        }
        return ESP_FAIL;
    }
    if (!unlock_state_gate_or_quarantine()) {
        return ESP_FAIL;
    }
    return send_result(http_request, &result);
}

esp_err_t companion_s3_lan_http_server_start(companion_s3_lan_http_runtime_t *runtime) {
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    httpd_uri_t intent_uri = {
        .uri = COMPANION_S3_LAN_HTTP_URI,
        .method = HTTP_POST,
        .handler = intent_handler,
        .user_ctx = &server_context,
    };
    httpd_uri_t index_uri = {.uri = COMPANION_S3_LAN_HTTP_INDEX_URI,
                             .method = HTTP_GET,
                             .handler = pwa_asset_handler,
                             .user_ctx = &server_context};
    httpd_uri_t app_uri = {.uri = COMPANION_S3_LAN_HTTP_APP_URI,
                           .method = HTTP_GET,
                           .handler = pwa_asset_handler,
                           .user_ctx = &server_context};
    httpd_uri_t manifest_uri = {.uri = COMPANION_S3_LAN_HTTP_MANIFEST_URI,
                                .method = HTTP_GET,
                                .handler = pwa_asset_handler,
                                .user_ctx = &server_context};
    httpd_uri_t status_uri = {.uri = COMPANION_S3_LAN_HTTP_STATUS_URI,
                              .method = HTTP_GET,
                              .handler = state_handler,
                              .user_ctx = &server_context};
    httpd_uri_t mood_week_uri = {.uri = COMPANION_S3_LAN_HTTP_MOOD_WEEK_URI,
                                 .method = HTTP_GET,
                                 .handler = state_handler,
                                 .user_ctx = &server_context};
    httpd_uri_t privacy_uri = {.uri = COMPANION_S3_LAN_HTTP_PRIVACY_URI,
                               .method = HTTP_POST,
                               .handler = privacy_handler,
                               .user_ctx = &server_context};
    httpd_uri_t environment_uri = {.uri = COMPANION_S3_LAN_HTTP_ENVIRONMENT_URI,
                                   .method = HTTP_GET,
                                   .handler = state_handler,
                                   .user_ctx = &server_context};
    httpd_uri_t home_uri = {.uri = COMPANION_S3_LAN_HTTP_HOME_URI,
                            .method = HTTP_GET,
                            .handler = state_handler,
                            .user_ctx = &server_context};
    httpd_uri_t photo_uri = {.uri = COMPANION_S3_LAN_HTTP_PHOTO_URI,
                             .method = HTTP_GET,
                             .handler = photo_handler,
                             .user_ctx = &server_context};
    httpd_uri_t aligned_face_uri = {.uri = COMPANION_S3_LAN_HTTP_ALIGNED_FACE_URI,
                                    .method = HTTP_POST,
                                    .handler = photo_handler,
                                    .user_ctx = &server_context};
    httpd_uri_t enroll_face_uri = {.uri = COMPANION_S3_LAN_HTTP_ENROLL_FACE_URI,
                                   .method = HTTP_POST,
                                   .handler = photo_handler,
                                   .user_ctx = &server_context};
    httpd_uri_t recognize_face_uri = {.uri = COMPANION_S3_LAN_HTTP_RECOGNIZE_FACE_URI,
                                      .method = HTTP_POST,
                                      .handler = photo_handler,
                                      .user_ctx = &server_context};
    httpd_uri_t video_uri = {.uri = COMPANION_S3_LAN_HTTP_VIDEO_URI,
                             .method = HTTP_GET,
                             .handler = video_handler,
                             .user_ctx = &server_context};
    httpd_uri_t guided_face_uri = {.uri = COMPANION_S3_LAN_HTTP_GUIDED_FACE_URI,
                                   .method = HTTP_GET,
                                   .handler = video_handler,
                                   .user_ctx = &server_context};
    httpd_uri_t face_model_detector_uri = {
        .uri = COMPANION_S3_LAN_HTTP_FACE_MODEL_DETECTOR_URI,
        .method = HTTP_POST,
        .handler = face_model_deployment_handler,
        .user_ctx = &server_context,
    };
    httpd_uri_t face_model_feature_uri = {
        .uri = COMPANION_S3_LAN_HTTP_FACE_MODEL_FEATURE_URI,
        .method = HTTP_POST,
        .handler = face_model_deployment_handler,
        .user_ctx = &server_context,
    };
    httpd_uri_t face_model_msr_uri = {
        .uri = COMPANION_S3_LAN_HTTP_FACE_MODEL_MSR_URI,
        .method = HTTP_POST,
        .handler = face_model_deployment_handler,
        .user_ctx = &server_context,
    };
    httpd_uri_t face_model_mnp_uri = {
        .uri = COMPANION_S3_LAN_HTTP_FACE_MODEL_MNP_URI,
        .method = HTTP_POST,
        .handler = face_model_deployment_handler,
        .user_ctx = &server_context,
    };
    httpd_uri_t tts_asset_uri = {
        .uri = COMPANION_S3_LAN_HTTP_TTS_ASSET_URI,
        .method = HTTP_POST,
        .handler = tts_asset_deployment_handler,
        .user_ctx = &server_context,
    };
    httpd_uri_t chat_submit_uri = {.uri = COMPANION_S3_LAN_HTTP_CHAT_URI,
                                   .method = HTTP_POST,
                                   .handler = chat_submit_handler,
                                   .user_ctx = &server_context};
    httpd_uri_t chat_result_uri = {.uri = COMPANION_S3_LAN_HTTP_CHAT_URI,
                                   .method = HTTP_GET,
                                   .handler = chat_result_handler,
                                   .user_ctx = &server_context};
    httpd_uri_t session_uri = {.uri = COMPANION_S3_LAN_HTTP_SESSION_URI,
                               .method = HTTP_POST,
                               .handler = session_bootstrap_handler,
                               .user_ctx = &server_context};
    httpd_uri_t owner_status_uri = {
        .uri = "/api/v1/owner", .method = HTTP_GET, .handler = owner_status_handler};
    httpd_uri_t owner_setup_uri = {
        .uri = "/api/v1/owner", .method = HTTP_POST, .handler = owner_credentials_handler};
    httpd_uri_t owner_login_uri = {
        .uri = "/api/v1/session/pin", .method = HTTP_POST, .handler = owner_credentials_handler};
    httpd_uri_t alarms_uri = {
        .uri = "/api/v1/alarms", .method = HTTP_GET, .handler = alarms_handler};
    httpd_uri_t alarm_upsert_uri = {
        .uri = "/api/v1/alarms/upsert", .method = HTTP_POST, .handler = alarms_handler};
    httpd_uri_t alarm_delete_uri = {
        .uri = "/api/v1/alarms/delete", .method = HTTP_POST, .handler = alarms_handler};
    httpd_uri_t alarm_clock_uri = {
        .uri = "/api/v1/alarms/clock", .method = HTTP_POST, .handler = alarms_handler};
    httpd_uri_t members_list_uri = {
        .uri = "/api/v1/members", .method = HTTP_GET, .handler = members_handler};
    httpd_uri_t members_create_uri = {
        .uri = "/api/v1/members", .method = HTTP_POST, .handler = members_handler};
    httpd_uri_t members_update_uri = {
        .uri = "/api/v1/members/update", .method = HTTP_POST, .handler = members_handler};
    httpd_uri_t members_reset_uri = {
        .uri = "/api/v1/members/reset-password", .method = HTTP_POST, .handler = members_handler};
    httpd_uri_t members_delete_uri = {
        .uri = "/api/v1/members/delete", .method = HTTP_POST, .handler = members_handler};
    httpd_uri_t radios_get_uri = {
        .uri = "/api/v1/radios", .method = HTTP_GET, .handler = radios_handler};
    httpd_uri_t radios_post_uri = {
        .uri = "/api/v1/radios", .method = HTTP_POST, .handler = radios_handler};
    httpd_uri_t session_pairing_uri = {
        .uri = COMPANION_S3_LAN_HTTP_SESSION_PAIRING_URI,
        .method = HTTP_POST,
        .handler = administrator_pairing_handler,
        .user_ctx = &server_context,
    };
    httpd_uri_t xiaozhi_config_uri = {.uri = COMPANION_S3_LAN_HTTP_XIAOZHI_CONFIG_URI,
                                      .method = HTTP_POST,
                                      .handler = xiaozhi_config_handler,
                                      .user_ctx = &server_context};
    httpd_uri_t xiaozhi_revoke_uri = {.uri = COMPANION_S3_LAN_HTTP_XIAOZHI_CONFIG_URI,
                                      .method = HTTP_DELETE,
                                      .handler = xiaozhi_config_handler,
                                      .user_ctx = &server_context};
    httpd_uri_t xiaozhi_interaction_uri = {.uri = COMPANION_S3_LAN_HTTP_XIAOZHI_INTERACTION_URI,
                                           .method = HTTP_POST,
                                           .handler = xiaozhi_interaction_handler,
                                           .user_ctx = &server_context};
    httpd_uri_t online_ai_config_uri = {.uri = COMPANION_S3_LAN_HTTP_ONLINE_AI_CONFIG_URI,
                                        .method = HTTP_POST,
                                        .handler = online_ai_config_handler,
                                        .user_ctx = &server_context};
    httpd_uri_t online_ai_revoke_uri = {.uri = COMPANION_S3_LAN_HTTP_ONLINE_AI_CONFIG_URI,
                                        .method = HTTP_DELETE,
                                        .handler = online_ai_config_handler,
                                        .user_ctx = &server_context};
    httpd_uri_t wifi_config_uri = {.uri = COMPANION_S3_LAN_HTTP_WIFI_CONFIG_URI,
                                   .method = HTTP_POST,
                                   .handler = wifi_config_handler,
                                   .user_ctx = &server_context};
    httpd_uri_t wifi_revoke_uri = {.uri = COMPANION_S3_LAN_HTTP_WIFI_CONFIG_URI,
                                   .method = HTTP_DELETE,
                                   .handler = wifi_config_handler,
                                   .user_ctx = &server_context};
    httpd_uri_t espclaw_qr_start_uri = {
        .uri = COMPANION_S3_LAN_HTTP_ESPCLAW_QR_URI,
        .method = HTTP_POST,
        .handler = espclaw_wechat_qr_handler,
        .user_ctx = &server_context,
    };
    httpd_uri_t espclaw_qr_status_uri = {
        .uri = COMPANION_S3_LAN_HTTP_ESPCLAW_QR_URI,
        .method = HTTP_GET,
        .handler = espclaw_wechat_qr_handler,
        .user_ctx = &server_context,
    };
    httpd_uri_t espclaw_qr_cancel_uri = {
        .uri = COMPANION_S3_LAN_HTTP_ESPCLAW_QR_URI,
        .method = HTTP_DELETE,
        .handler = espclaw_wechat_qr_handler,
        .user_ctx = &server_context,
    };
    httpd_uri_t espclaw_config_uri = {
        .uri = COMPANION_S3_LAN_HTTP_ESPCLAW_CONFIG_URI,
        .method = HTTP_POST,
        .handler = espclaw_wechat_config_handler,
        .user_ctx = &server_context,
    };
    httpd_uri_t espclaw_provider_config_get_uri = {
        .uri = COMPANION_S3_LAN_HTTP_ESPCLAW_PROVIDER_CONFIG_URI,
        .method = HTTP_GET,
        .handler = espclaw_provider_config_handler,
        .user_ctx = &server_context,
    };
    httpd_uri_t espclaw_provider_config_post_uri = {
        .uri = COMPANION_S3_LAN_HTTP_ESPCLAW_PROVIDER_CONFIG_URI,
        .method = HTTP_POST,
        .handler = espclaw_provider_config_handler,
        .user_ctx = &server_context,
    };
    httpd_uri_t espclaw_provider_config_delete_uri = {
        .uri = COMPANION_S3_LAN_HTTP_ESPCLAW_PROVIDER_CONFIG_URI,
        .method = HTTP_DELETE,
        .handler = espclaw_provider_config_handler,
        .user_ctx = &server_context,
    };
    esp_err_t status;

    if (server_context.state_gate == NULL) {
        server_context.state_gate = xSemaphoreCreateMutexStatic(&server_context.state_gate_control);
    }
    if (server_context.recovery_mutex == NULL) {
        server_context.recovery_mutex =
            xSemaphoreCreateMutexStatic(&server_context.recovery_mutex_control);
    }
    if (server_context.state_gate == NULL || server_context.recovery_mutex == NULL ||
        atomic_load(&server_context.terminal_handoff_failure) || !lock_recovery()) {
        return ESP_FAIL;
    }
    if (runtime == NULL || server_context.server != NULL || server_context.runtime != NULL ||
        server_context.queue != NULL || server_context.runtime_mutex != NULL ||
        server_context.quarantined || server_context.server_stopped ||
        server_context.ownership.retired_request_pending ||
        server_context.ownership.recovery_request_id != 0U ||
        server_context.ownership.malformed_request_pending ||
        server_context.ownership.taken_request_id != 0U ||
        server_context.ownership.taken_reservation_required) {
        (void)unlock_recovery_or_quarantine();
        return ESP_ERR_INVALID_STATE;
    }
    clear_taken_request();
    atomic_store(&server_context.stopping, false);
    atomic_store(&server_context.quarantined, false);
    atomic_store(&server_context.server_stopped, false);
    atomic_store(&server_context.quarantine_drained, false);
    ownership_clear_recovery(&server_context.ownership);
    ownership_clear_malformed(&server_context.ownership);
    server_context.runtime = runtime;
    if (!unlock_recovery_or_quarantine()) {
        return ESP_FAIL;
    }
    server_context.queue = xQueueCreateStatic(
        1U, sizeof(pending_intent_t), server_context.queue_storage, &server_context.queue_control);
    server_context.runtime_mutex = xSemaphoreCreateMutexStatic(&server_context.mutex_control);
    if (server_context.queue == NULL || server_context.runtime_mutex == NULL) {
        return clear_server_context() ? ESP_ERR_NO_MEM : ESP_FAIL;
    }
    if (!restore_mood_history()) {
        ESP_LOGW(TAG, "encrypted mood history unavailable; weekly history route remains closed");
    }
    /* Include every method registration, member/radio APIs, and both WeChat webhooks. */
    config.max_uri_handlers = 72U;
    config.stack_size = companion_s3_lan_http_task_stack_size();
    /* Owner provisioning and other handlers write flash synchronously.
     * Their stack must remain accessible when the flash driver disables cache. */
    config.task_caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
    status = httpd_start(&server_context.server, &config);
    if (status != ESP_OK) {
        return clear_server_context() ? status : ESP_FAIL;
    }
    status = httpd_register_uri_handler(server_context.server, &intent_uri);
    const httpd_method_t cota_methods[] = {HTTP_GET, HTTP_PUT, HTTP_POST, HTTP_DELETE};
    for (size_t i = 0U; status == ESP_OK && i < sizeof(cota_methods) / sizeof(cota_methods[0]);
         ++i) {
        const httpd_uri_t cota_uri = {.uri = "/api/v1/ota/package",
                                      .method = cota_methods[i],
                                      .handler = cota_package_handler,
                                      .user_ctx = &server_context};
        status = httpd_register_uri_handler(server_context.server, &cota_uri);
    }
    if (status == ESP_OK) {
        const httpd_uri_t cota_select_uri = {.uri = "/api/v1/ota/select",
                                             .method = HTTP_POST,
                                             .handler = cota_select_handler,
                                             .user_ctx = &server_context};
        status = httpd_register_uri_handler(server_context.server, &cota_select_uri);
    }
    if (status == ESP_OK) {
        const httpd_uri_t cota_install_uri = {.uri = "/api/v1/ota/install",
                                              .method = HTTP_POST,
                                              .handler = cota_install_handler,
                                              .user_ctx = &server_context};
        status = httpd_register_uri_handler(server_context.server, &cota_install_uri);
    }
    if (status == ESP_OK) {
        const httpd_uri_t cota_trust_uri = {.uri = "/api/v1/ota/trust/reaffirm",
                                            .method = HTTP_POST,
                                            .handler = cota_trust_handler,
                                            .user_ctx = &server_context};
        status = httpd_register_uri_handler(server_context.server, &cota_trust_uri);
    }
    if (status == ESP_OK) {
        status = httpd_register_uri_handler(server_context.server, &index_uri);
    }
    if (status == ESP_OK) {
        status = httpd_register_uri_handler(server_context.server, &app_uri);
    }
    if (status == ESP_OK) {
        status = httpd_register_uri_handler(server_context.server, &manifest_uri);
    }
    if (status == ESP_OK) {
        status = httpd_register_uri_handler(server_context.server, &status_uri);
    }
    if (status == ESP_OK) {
        status = httpd_register_uri_handler(server_context.server, &mood_week_uri);
    }
    if (status == ESP_OK) {
        status = httpd_register_uri_handler(server_context.server, &privacy_uri);
    }
    if (status == ESP_OK) {
        status = httpd_register_uri_handler(server_context.server, &environment_uri);
    }
    if (status == ESP_OK) {
        status = httpd_register_uri_handler(server_context.server, &home_uri);
    }
    if (status == ESP_OK) {
        status = httpd_register_uri_handler(server_context.server, &photo_uri);
    }
    if (status == ESP_OK) {
        status = httpd_register_uri_handler(server_context.server, &video_uri);
    }
    if (status == ESP_OK) {
        status = httpd_register_uri_handler(server_context.server, &face_model_detector_uri);
    }
    if (status == ESP_OK) {
        status = httpd_register_uri_handler(server_context.server, &face_model_feature_uri);
    }
    if (status == ESP_OK) {
        status = httpd_register_uri_handler(server_context.server, &face_model_msr_uri);
    }
    if (status == ESP_OK) {
        status = httpd_register_uri_handler(server_context.server, &face_model_mnp_uri);
    }
    if (status == ESP_OK) {
        status = httpd_register_uri_handler(server_context.server, &tts_asset_uri);
    }
    if (status == ESP_OK) {
        status = httpd_register_uri_handler(server_context.server, &aligned_face_uri);
    }
    if (status == ESP_OK) {
        status = httpd_register_uri_handler(server_context.server, &enroll_face_uri);
    }
    if (status == ESP_OK) {
        status = httpd_register_uri_handler(server_context.server, &recognize_face_uri);
    }
    if (status == ESP_OK) {
        status = httpd_register_uri_handler(server_context.server, &guided_face_uri);
    }
    if (status == ESP_OK) {
        status = httpd_register_uri_handler(server_context.server, &chat_submit_uri);
    }
    if (status == ESP_OK) {
        status = httpd_register_uri_handler(server_context.server, &chat_result_uri);
    }
    if (status == ESP_OK) {
        status = httpd_register_uri_handler(server_context.server, &session_uri);
    }
    if (status == ESP_OK) {
        status = httpd_register_uri_handler(server_context.server, &owner_status_uri);
    }
    if (status == ESP_OK) {
        status = httpd_register_uri_handler(server_context.server, &owner_setup_uri);
    }
    if (status == ESP_OK) {
        status = httpd_register_uri_handler(server_context.server, &owner_login_uri);
    }
    if (status == ESP_OK) {
        status = httpd_register_uri_handler(server_context.server, &alarms_uri);
    }
    if (status == ESP_OK) {
        status = httpd_register_uri_handler(server_context.server, &alarm_upsert_uri);
    }
    if (status == ESP_OK) {
        status = httpd_register_uri_handler(server_context.server, &alarm_delete_uri);
    }
    if (status == ESP_OK) {
        status = httpd_register_uri_handler(server_context.server, &alarm_clock_uri);
    }
    if (status == ESP_OK) {
        status = httpd_register_uri_handler(server_context.server, &members_list_uri);
    }
    if (status == ESP_OK) {
        status = httpd_register_uri_handler(server_context.server, &members_create_uri);
    }
    if (status == ESP_OK) {
        status = httpd_register_uri_handler(server_context.server, &members_update_uri);
    }
    if (status == ESP_OK) {
        status = httpd_register_uri_handler(server_context.server, &members_reset_uri);
    }
    if (status == ESP_OK) {
        status = httpd_register_uri_handler(server_context.server, &members_delete_uri);
    }
    if (status == ESP_OK) {
        status = httpd_register_uri_handler(server_context.server, &radios_get_uri);
    }
    if (status == ESP_OK) {
        status = httpd_register_uri_handler(server_context.server, &radios_post_uri);
    }
    if (status == ESP_OK) {
        status = httpd_register_uri_handler(server_context.server, &session_pairing_uri);
    }
    if (status == ESP_OK) {
        status = httpd_register_uri_handler(server_context.server, &xiaozhi_config_uri);
    }
    if (status == ESP_OK) {
        status = httpd_register_uri_handler(server_context.server, &xiaozhi_revoke_uri);
    }
    if (status == ESP_OK) {
        status = httpd_register_uri_handler(server_context.server, &xiaozhi_interaction_uri);
    }
    if (status == ESP_OK) {
        status = httpd_register_uri_handler(server_context.server, &online_ai_config_uri);
    }
    if (status == ESP_OK) {
        status = httpd_register_uri_handler(server_context.server, &online_ai_revoke_uri);
    }
    if (status == ESP_OK) {
        status = httpd_register_uri_handler(server_context.server, &wifi_config_uri);
    }
    if (status == ESP_OK) {
        status = httpd_register_uri_handler(server_context.server, &wifi_revoke_uri);
    }
    if (status == ESP_OK) {
        status = httpd_register_uri_handler(server_context.server, &espclaw_qr_start_uri);
    }
    if (status == ESP_OK) {
        status = httpd_register_uri_handler(server_context.server, &espclaw_qr_status_uri);
    }
    if (status == ESP_OK) {
        status = httpd_register_uri_handler(server_context.server, &espclaw_qr_cancel_uri);
    }
    if (status == ESP_OK) {
        status = httpd_register_uri_handler(server_context.server, &espclaw_config_uri);
    }
    if (status == ESP_OK) {
        status =
            httpd_register_uri_handler(server_context.server, &espclaw_provider_config_get_uri);
    }
    if (status == ESP_OK) {
        status =
            httpd_register_uri_handler(server_context.server, &espclaw_provider_config_post_uri);
    }
    if (status == ESP_OK) {
        status =
            httpd_register_uri_handler(server_context.server, &espclaw_provider_config_delete_uri);
    }
    if (status == ESP_OK && server_context.wechat_get_uri != NULL) {
        status = httpd_register_uri_handler(server_context.server, server_context.wechat_get_uri);
    }
    if (status == ESP_OK && server_context.wechat_post_uri != NULL) {
        status = httpd_register_uri_handler(server_context.server, server_context.wechat_post_uri);
    }
    if (status != ESP_OK) {
        esp_err_t stop_status = abort_started_server();
        if (stop_status != ESP_OK) {
            return stop_status;
        }
    } else {
        const esp_err_t discovery_status = start_lan_discovery(config.server_port);
        if (discovery_status != ESP_OK) {
            ESP_LOGW(TAG, "LAN discovery unavailable: %s", esp_err_to_name(discovery_status));
        }
    }
    return status;
}

esp_err_t companion_s3_lan_http_server_begin_stop(void) {
    SemaphoreHandle_t runtime_mutex;
    esp_err_t status = ESP_OK;
    lan_http_discard_result_t discard_result;

    if (atomic_load(&server_context.terminal_handoff_failure)) {
        return ESP_FAIL;
    }
    if (server_context.quarantined) {
        goto quarantine_path;
    }
    /* Serialize lifecycle-path selection with every normal runtime operation.
     * A handler that is between a failed runtime give and quarantine
     * publication owns this gate, so this bounded probe fails and cannot
     * commit to xSemaphoreTake(runtime_mutex, portMAX_DELAY). */
    if (!lock_state_gate()) {
        return ESP_FAIL;
    }
    if (server_context.quarantined) {
        if (!unlock_state_gate_or_quarantine()) {
            return ESP_FAIL;
        }
        goto quarantine_path;
    }
    runtime_mutex = server_context.runtime_mutex;
    if (runtime_mutex == NULL) {
        (void)unlock_state_gate_or_quarantine();
        return ESP_ERR_INVALID_STATE;
    }
    if (server_context.quarantined) {
        if (!unlock_state_gate_or_quarantine()) {
            return ESP_FAIL;
        }
        goto quarantine_path;
    }
    if (xSemaphoreTake(runtime_mutex, portMAX_DELAY) != pdTRUE) {
        (void)unlock_state_gate_or_quarantine();
        return ESP_FAIL;
    }
    if (server_context.quarantined) {
        if (!release_runtime_and_state(runtime_mutex)) {
            return ESP_FAIL;
        }
        goto quarantine_path;
    }
    if (server_context.server == NULL || server_context.runtime == NULL ||
        server_context.queue == NULL) {
        status = ESP_ERR_INVALID_STATE;
    } else {
        /* Keep the queue and runtime alive while the lifecycle owner releases
         * in-flight and queued reservations. Ordinary HTTP admission is
         * rejected from this point onward. */
        atomic_store(&server_context.stopping, true);
    }
    if (!release_runtime_and_state(runtime_mutex)) {
        return ESP_FAIL;
    }
    return status;

quarantine_path:
    if (server_context.quarantined) {
        if (!wait_media_idle()) {
            return ESP_ERR_TIMEOUT;
        }
        if (!lock_recovery()) {
            return ESP_FAIL;
        }
        if (server_context.server == NULL && server_context.queue == NULL &&
            server_context.runtime_mutex == NULL && server_context.runtime != NULL) {
            atomic_store(&server_context.stopping, true);
            atomic_store(&server_context.quarantine_drained, true);
            return unlock_recovery_or_quarantine() ? ESP_OK : ESP_FAIL;
        }
        if (server_context.server == NULL || server_context.runtime == NULL ||
            server_context.queue == NULL) {
            (void)unlock_recovery_or_quarantine();
            return ESP_ERR_INVALID_STATE;
        }
        /* The failed handoff makes the mutex ownership unusable. Admission is
         * already closed, so recover the queue and reservation directly and
         * leave detachment to the normal stop callback. */
        atomic_store(&server_context.stopping, true);
        (void)discard_queued_intent_locked(server_context.runtime, server_context.queue,
                                           &discard_result);
        if (!discard_result.success || !acknowledge_taken_request(server_context.runtime) ||
            !acknowledge_malformed_request(server_context.runtime) ||
            !acknowledge_recovery_request(server_context.runtime)) {
            (void)unlock_recovery_or_quarantine();
            return ESP_FAIL;
        }
        atomic_store(&server_context.quarantine_drained, true);
        if (!unlock_recovery_or_quarantine()) {
            return ESP_FAIL;
        }
        return ESP_OK;
    }
    return ESP_ERR_INVALID_STATE;
}

esp_err_t companion_s3_lan_http_server_stop(void) {
    esp_err_t status;
    httpd_handle_t server = NULL;
    SemaphoreHandle_t runtime_mutex;
    companion_s3_lan_http_runtime_t *runtime = NULL;
    QueueHandle_t queue = NULL;
    lan_http_discard_result_t discard_result;

    atomic_store(&server_context.stopping, true);
    stop_lan_discovery();
    if (!wait_media_idle()) {
        return ESP_ERR_TIMEOUT;
    }
    if (atomic_load(&server_context.terminal_handoff_failure)) {
        return ESP_FAIL;
    }
    if (server_context.quarantined) {
        return stop_quarantined_server();
    }
    if (server_context.server_stopped) {
        if (!lock_state_gate()) {
            return ESP_FAIL;
        }
        if (server_context.quarantined) {
            if (!unlock_state_gate_or_quarantine()) {
                return ESP_FAIL;
            }
            return stop_quarantined_server();
        }
        runtime_mutex = server_context.runtime_mutex;
        runtime = server_context.runtime;
        queue = server_context.queue;
        if (runtime_mutex == NULL || runtime == NULL || queue == NULL ||
            xSemaphoreTake(runtime_mutex, portMAX_DELAY) != pdTRUE) {
            (void)unlock_state_gate_or_quarantine();
            return ESP_FAIL;
        }
        if (server_context.quarantined) {
            if (!give_runtime_mutex_or_quarantine(runtime_mutex) ||
                !unlock_state_gate_or_quarantine()) {
                return ESP_FAIL;
            }
            return stop_quarantined_server();
        }
        if (!lock_recovery()) {
            (void)give_runtime_mutex_or_quarantine(runtime_mutex);
            (void)unlock_state_gate_or_quarantine();
            return ESP_FAIL;
        }
        /* A previous cleanup attempt may have detached HTTP successfully but
         * left a committed queue or recovery token. Reconcile it before the
         * context can be cleared on this retry. */
        (void)discard_queued_intent_locked(runtime, queue, &discard_result);
        if (!discard_result.success || !acknowledge_taken_request(runtime) ||
            !acknowledge_malformed_request(runtime) || !acknowledge_recovery_request(runtime)) {
            (void)unlock_recovery_or_quarantine();
            (void)give_runtime_mutex_or_quarantine(runtime_mutex);
            (void)unlock_state_gate_or_quarantine();
            return ESP_FAIL;
        }
        record_retired_request_locked();
        clear_taken_request();
        if (!give_runtime_mutex_or_quarantine(runtime_mutex)) {
            (void)unlock_state_gate_or_quarantine();
            return ESP_FAIL;
        }
        if (!unlock_state_gate_or_quarantine()) {
            return ESP_FAIL;
        }
        return finalize_server_context_after_recovery_handoff() ? ESP_OK : ESP_FAIL;
    }
    if (server_context.server == NULL || server_context.runtime_mutex == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    if (!lock_state_gate()) {
        return ESP_FAIL;
    }
    if (server_context.quarantined) {
        if (!unlock_state_gate_or_quarantine()) {
            return ESP_FAIL;
        }
        return stop_quarantined_server();
    }
    runtime_mutex = server_context.runtime_mutex;
    if (xSemaphoreTake(runtime_mutex, portMAX_DELAY) != pdTRUE) {
        (void)unlock_state_gate_or_quarantine();
        return ESP_FAIL;
    }
    if (server_context.quarantined) {
        if (!give_runtime_mutex_or_quarantine(runtime_mutex) ||
            !unlock_state_gate_or_quarantine()) {
            return ESP_FAIL;
        }
        return stop_quarantined_server();
    }
    if (server_context.server == NULL || server_context.runtime == NULL ||
        server_context.queue == NULL) {
        status = ESP_ERR_INVALID_STATE;
    } else {
        /* Admission remains closed while httpd_stop waits for handlers. Do
         * not hold this mutex there: a handler may still need it to observe
         * the closed state and return. */
        atomic_store(&server_context.stopping, true);
        server = server_context.server;
        runtime = server_context.runtime;
        queue = server_context.queue;
        if (!lock_recovery()) {
            status = ESP_FAIL;
        } else {
            (void)discard_queued_intent_locked(runtime, queue, &discard_result);
            status = discard_result.success && acknowledge_taken_request(runtime) &&
                             acknowledge_malformed_request(runtime) &&
                             acknowledge_recovery_request(runtime)
                         ? ESP_OK
                         : ESP_FAIL;
            if (!unlock_recovery_or_quarantine()) {
                status = ESP_FAIL;
            }
        }
    }
    if (!give_runtime_mutex_or_quarantine(runtime_mutex)) {
        (void)unlock_state_gate_or_quarantine();
        return ESP_FAIL;
    }
    if (!unlock_state_gate_or_quarantine()) {
        return ESP_FAIL;
    }
    if (status != ESP_OK) {
        return status;
    }

    if (!wait_media_idle()) {
        return ESP_ERR_TIMEOUT;
    }
    status = httpd_stop(server);
    if (status != ESP_OK) {
        return status;
    }
    /* The HTTP handle is detached now. Mark that fact before any cleanup
     * operation that may fail so a retry cannot call httpd_stop again. */
    atomic_store(&server_context.server_stopped, true);
    if (!lock_state_gate()) {
        return ESP_FAIL;
    }
    if (server_context.quarantined) {
        if (!unlock_state_gate_or_quarantine()) {
            return ESP_FAIL;
        }
        return stop_quarantined_server();
    }
    if (xSemaphoreTake(runtime_mutex, portMAX_DELAY) != pdTRUE) {
        (void)unlock_state_gate_or_quarantine();
        return ESP_FAIL;
    }
    if (server_context.quarantined) {
        if (!give_runtime_mutex_or_quarantine(runtime_mutex) ||
            !unlock_state_gate_or_quarantine()) {
            return ESP_FAIL;
        }
        return stop_quarantined_server();
    }
    if (!lock_recovery()) {
        (void)give_runtime_mutex_or_quarantine(runtime_mutex);
        (void)unlock_state_gate_or_quarantine();
        return ESP_FAIL;
    }
    /* A handler may have published recovery ownership while httpd_stop waited
     * for detachment. No new handler can add ownership after this boundary. */
    (void)discard_queued_intent_locked(runtime, queue, &discard_result);
    if (!discard_result.success || !acknowledge_taken_request(runtime) ||
        !acknowledge_malformed_request(runtime) || !acknowledge_recovery_request(runtime)) {
        (void)unlock_recovery_or_quarantine();
        (void)give_runtime_mutex_or_quarantine(runtime_mutex);
        (void)unlock_state_gate_or_quarantine();
        return ESP_FAIL;
    }
    record_retired_request_locked();
    clear_taken_request();
    if (!give_runtime_mutex_or_quarantine(runtime_mutex)) {
        (void)unlock_state_gate_or_quarantine();
        return ESP_FAIL;
    }
    if (!unlock_state_gate_or_quarantine()) {
        return ESP_FAIL;
    }
    return finalize_server_context_after_recovery_handoff() ? ESP_OK : ESP_FAIL;
}

static lan_http_lock_result_t runtime_try_lock(companion_s3_lan_http_runtime_t **runtime,
                                               QueueHandle_t *queue,
                                               SemaphoreHandle_t *runtime_mutex,
                                               bool allow_stopping) {
    SemaphoreHandle_t candidate_mutex;

    if (runtime == NULL || queue == NULL || runtime_mutex == NULL) {
        return LAN_HTTP_LOCK_ERROR;
    }
    if (atomic_load(&server_context.terminal_handoff_failure) ||
        server_context.state_gate == NULL) {
        return LAN_HTTP_LOCK_ERROR;
    }
    if (!lock_state_gate()) {
        return atomic_load(&server_context.terminal_handoff_failure) ? LAN_HTTP_LOCK_ERROR
                                                                     : LAN_HTTP_LOCK_BUSY;
    }
    candidate_mutex = server_context.runtime_mutex;
    if (candidate_mutex == NULL || server_context.quarantined) {
        (void)unlock_state_gate_or_quarantine();
        return LAN_HTTP_LOCK_ERROR;
    }
    if (server_context.server == NULL || (!allow_stopping && server_context.stopping) ||
        server_context.server_stopped || server_context.runtime == NULL ||
        server_context.queue == NULL) {
        (void)unlock_state_gate_or_quarantine();
        return LAN_HTTP_LOCK_ERROR;
    }
    if (xSemaphoreTake(candidate_mutex, 0U) != pdTRUE) {
        return unlock_state_gate_or_quarantine() ? LAN_HTTP_LOCK_BUSY : LAN_HTTP_LOCK_ERROR;
    }
    *runtime = server_context.runtime;
    *queue = server_context.queue;
    *runtime_mutex = candidate_mutex;
    return LAN_HTTP_LOCK_ACQUIRED;
}

static bool runtime_lock(companion_s3_lan_http_runtime_t **runtime, QueueHandle_t *queue,
                         SemaphoreHandle_t *runtime_mutex, bool allow_stopping) {
    return runtime_try_lock(runtime, queue, runtime_mutex, allow_stopping) ==
           LAN_HTTP_LOCK_ACQUIRED;
}

static bool runtime_unlock(SemaphoreHandle_t runtime_mutex, bool updated) {
    return release_runtime_and_state(runtime_mutex) && updated;
}

static bool set_session_with_member(companion_role_t role, uint32_t session_id, uint32_t started_ms,
                                    bool temporary_photo_granted, uint32_t member_id,
                                    uint32_t member_epoch, uint16_t permissions, bool forever,
                                    int64_t expires_at_unix_ms) {
    bool updated;
    companion_s3_remote_policy_state_t bridge_snapshot;
    companion_s3_lan_http_runtime_t snapshot;
    QueueHandle_t queue;
    SemaphoreHandle_t runtime_mutex;
    companion_s3_lan_http_runtime_t *runtime;

    if (!runtime_lock(&runtime, &queue, &runtime_mutex, false)) {
        return false;
    }
    snapshot = *runtime;
    bridge_snapshot = server_context.espclaw_bridge == NULL
                          ? (companion_s3_remote_policy_state_t){0}
                          : server_context.espclaw_bridge->agent.policy;
    updated = server_context.espclaw_bridge != NULL &&
              companion_s3_espclaw_target_bridge_set_session(server_context.espclaw_bridge, role,
                                                             session_id, started_ms,
                                                             temporary_photo_granted) &&
              companion_s3_lan_http_runtime_set_session(runtime, role, session_id, started_ms,
                                                        temporary_photo_granted);
    if (!updated && server_context.espclaw_bridge != NULL) {
        restore_espclaw_policy(&bridge_snapshot);
    }
    if (updated && runtime->admission_generation != snapshot.admission_generation) {
        const lan_http_discard_result_t discard_result = discard_queued_intent(runtime, queue);
        if (!discard_result.success) {
            if (!discard_result.committed) {
                *runtime = snapshot;
            }
            restore_espclaw_policy(&bridge_snapshot);
            updated = false;
        }
    }
    if (updated) {
        server_context.session_member_id = member_id;
        server_context.session_member_epoch = member_epoch;
        server_context.session_permissions = permissions;
        server_context.session_forever = forever;
        server_context.session_expires_at_unix_ms = forever ? 0 : expires_at_unix_ms;
    }
    return runtime_unlock(runtime_mutex, updated);
}

static void revoke_member_session(uint32_t member_id) {
    companion_s3_lan_http_runtime_t *runtime;
    QueueHandle_t queue;
    SemaphoreHandle_t runtime_mutex;
    if (member_id == 0U || !runtime_lock(&runtime, &queue, &runtime_mutex, false)) {
        return;
    }
    if (server_context.session_member_id == member_id) {
        runtime->policy.authenticated = false;
        runtime->policy.role = COMPANION_ROLE_UNKNOWN;
        runtime->policy.session_id = 0U;
        runtime->policy.session_started_ms = 0U;
        runtime->policy.temporary_photo_granted = false;
        runtime->admission_generation = next_admission_generation(runtime->admission_generation);
        if (server_context.espclaw_bridge != NULL) {
            server_context.espclaw_bridge->agent.policy.authenticated = false;
            server_context.espclaw_bridge->agent.policy.role = COMPANION_ROLE_UNKNOWN;
            server_context.espclaw_bridge->agent.policy.session_id = 0U;
        }
        server_context.session_member_id = 0U;
        server_context.session_member_epoch = 0U;
        server_context.session_permissions = 0U;
        server_context.session_forever = true;
        server_context.session_expires_at_unix_ms = 0;
        (void)discard_queued_intent(runtime, queue);
    }
    (void)release_runtime_and_state(runtime_mutex);
}

bool companion_s3_lan_http_server_set_session(companion_role_t role, uint32_t session_id,
                                              uint32_t started_ms, bool temporary_photo_granted) {
    bool updated;
    companion_s3_remote_policy_state_t bridge_snapshot;
    companion_s3_lan_http_runtime_t snapshot;
    QueueHandle_t queue;
    SemaphoreHandle_t runtime_mutex;
    companion_s3_lan_http_runtime_t *runtime;

    if (!runtime_lock(&runtime, &queue, &runtime_mutex, false)) {
        return false;
    }
    snapshot = *runtime;
    bridge_snapshot = server_context.espclaw_bridge == NULL
                          ? (companion_s3_remote_policy_state_t){0}
                          : server_context.espclaw_bridge->agent.policy;
    updated = server_context.espclaw_bridge != NULL &&
              companion_s3_espclaw_target_bridge_set_session(server_context.espclaw_bridge, role,
                                                             session_id, started_ms,
                                                             temporary_photo_granted) &&
              companion_s3_lan_http_runtime_set_session(runtime, role, session_id, started_ms,
                                                        temporary_photo_granted);
    if (!updated && server_context.espclaw_bridge != NULL) {
        restore_espclaw_policy(&bridge_snapshot);
    }
    if (updated && runtime->admission_generation != snapshot.admission_generation) {
        const lan_http_discard_result_t discard_result = discard_queued_intent(runtime, queue);
        if (!discard_result.success) {
            if (!discard_result.committed) {
                *runtime = snapshot;
            }
            restore_espclaw_policy(&bridge_snapshot);
            updated = false;
        }
    }
    if (updated) {
        server_context.session_member_id = 0U;
        server_context.session_member_epoch = 0U;
        server_context.session_permissions =
            role == COMPANION_ROLE_ADMINISTRATOR ? COMPANION_S3_MEMBER_PERM_ALL : 0U;
        server_context.session_forever = true;
        server_context.session_expires_at_unix_ms = 0;
    }
    return runtime_unlock(runtime_mutex, updated);
}

bool companion_s3_lan_http_server_set_connectivity(companion_s3_connectivity_t connectivity) {
    bool updated;
    companion_s3_lan_http_runtime_t snapshot;
    QueueHandle_t queue;
    SemaphoreHandle_t runtime_mutex;
    companion_s3_lan_http_runtime_t *runtime;

    if (!runtime_lock(&runtime, &queue, &runtime_mutex, false)) {
        return false;
    }
    snapshot = *runtime;
    updated = companion_s3_lan_http_runtime_set_connectivity(runtime, connectivity);
    if (updated && runtime->admission_generation != snapshot.admission_generation) {
        const lan_http_discard_result_t discard_result = discard_queued_intent(runtime, queue);
        if (!discard_result.success) {
            if (!discard_result.committed) {
                *runtime = snapshot;
            }
            updated = false;
        }
    }
    return runtime_unlock(runtime_mutex, updated);
}

bool companion_s3_lan_http_server_set_u5_telemetry(
    const companion_uart_u5_telemetry_frame_t *telemetry, uint32_t received_at_ms) {
    QueueHandle_t queue;
    SemaphoreHandle_t runtime_mutex;
    companion_s3_lan_http_runtime_t *runtime;
    bool updated;

    if (telemetry == NULL || !runtime_lock(&runtime, &queue, &runtime_mutex, false)) {
        return false;
    }
    (void)queue;
    (void)runtime;
    updated = companion_s3_pwa_source_facts_update_u5_telemetry(&server_context.pwa_facts,
                                                                telemetry, received_at_ms);
    return runtime_unlock(runtime_mutex, updated);
}

bool companion_s3_lan_http_server_set_u5_affect_context(
    const companion_uart_affect_context_frame_t *affect, uint32_t received_at_ms) {
    QueueHandle_t queue;
    SemaphoreHandle_t runtime_mutex;
    companion_s3_lan_http_runtime_t *runtime;
    bool updated;

    if (affect == NULL || !runtime_lock(&runtime, &queue, &runtime_mutex, false)) {
        return false;
    }
    (void)queue;
    (void)runtime;
    updated = companion_s3_pwa_source_facts_update_u5_affect(&server_context.pwa_facts, affect,
                                                             received_at_ms);
    if (updated) {
        const time_t unix_seconds = time(NULL);
        if (unix_seconds >= (time_t)MOOD_HISTORY_MIN_VALID_UNIX_SECONDS &&
            companion_s3_mood_history_record(&server_context.pwa_facts.mood_history,
                                             (uint64_t)unix_seconds, affect->valence,
                                             affect->arousal)) {
            server_context.mood_history_dirty = true;
            server_context.pwa_facts.mood_history_committed = false;
        }
    }
    return runtime_unlock(runtime_mutex, updated);
}

void companion_s3_lan_http_server_service_mood_history(void) {
    companion_s3_lan_http_runtime_t *runtime;
    QueueHandle_t queue;
    SemaphoreHandle_t runtime_mutex;
    companion_s3_mood_history_t snapshot;
    const time_t unix_seconds = time(NULL);
    const uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    bool should_persist;

    if (!runtime_lock(&runtime, &queue, &runtime_mutex, false)) {
        return;
    }
    (void)runtime;
    (void)queue;
    server_context.pwa_facts.mood_clock_ready =
        unix_seconds >= (time_t)MOOD_HISTORY_MIN_VALID_UNIX_SECONDS;
    if (server_context.pwa_facts.mood_clock_ready) {
        server_context.pwa_facts.mood_current_utc_day = (uint32_t)((uint64_t)unix_seconds / 86400U);
        if (companion_s3_mood_history_expire(&server_context.pwa_facts.mood_history,
                                             server_context.pwa_facts.mood_current_utc_day)) {
            server_context.mood_history_dirty = true;
            server_context.pwa_facts.mood_history_committed = false;
        }
    }
    should_persist = server_context.mood_history_dirty &&
                     server_context.pwa_facts.mood_persistence_ready &&
                     (server_context.mood_history_retry_at_ms == 0U ||
                      (int32_t)(now_ms - server_context.mood_history_retry_at_ms) >= 0);
    snapshot = server_context.pwa_facts.mood_history;
    if (!runtime_unlock(runtime_mutex, true) || !should_persist) {
        return;
    }

    /* cppcheck lacks target sdkconfig.h here; the firmware build sets this to 1. */
    // cppcheck-suppress knownConditionTrueFalse
    if (!persist_mood_history(&snapshot)) {
        ESP_LOGW(TAG, "encrypted mood history save failed; retry is delayed");
        if (runtime_lock(&runtime, &queue, &runtime_mutex, false)) {
            server_context.pwa_facts.mood_history_committed = false;
            server_context.mood_history_retry_at_ms = now_ms + 60000U;
            (void)runtime_unlock(runtime_mutex, true);
        }
        return;
    }

    if (runtime_lock(&runtime, &queue, &runtime_mutex, false)) {
        if (memcmp(&snapshot, &server_context.pwa_facts.mood_history, sizeof(snapshot)) == 0) {
            server_context.mood_history_dirty = false;
            server_context.mood_history_retry_at_ms = 0U;
            server_context.pwa_facts.mood_history_committed = true;
        }
        (void)runtime_unlock(runtime_mutex, true);
    }
}

bool companion_s3_lan_http_server_set_privacy(const companion_s3_privacy_context_t *privacy) {
    bool updated;
    companion_s3_lan_http_runtime_t snapshot;
    QueueHandle_t queue;
    SemaphoreHandle_t runtime_mutex;
    companion_s3_lan_http_runtime_t *runtime;

    if (!runtime_lock(&runtime, &queue, &runtime_mutex, false)) {
        return false;
    }
    snapshot = *runtime;
    updated = companion_s3_lan_http_runtime_set_privacy(runtime, privacy);
    if (updated && runtime->admission_generation != snapshot.admission_generation) {
        const lan_http_discard_result_t discard_result = discard_queued_intent(runtime, queue);
        if (!discard_result.success) {
            if (!discard_result.committed) {
                *runtime = snapshot;
            }
            updated = false;
        }
    }
    return runtime_unlock(runtime_mutex, updated);
}

bool companion_s3_lan_http_server_cancel_queued_intents(void) {
    QueueHandle_t queue;
    SemaphoreHandle_t runtime_mutex;
    companion_s3_lan_http_runtime_t *runtime;
    lan_http_discard_result_t discard_result;

    if (!runtime_lock(&runtime, &queue, &runtime_mutex, false)) {
        return false;
    }
    discard_result = discard_queued_intent(runtime, queue);
    return runtime_unlock(runtime_mutex, discard_result.success);
}

/* A normal take owns all three synchronization objects while it transfers queue
 * ownership. A runtime-mutex failure can still drain through recovery_mutex;
 * a failed recovery or state-gate give makes the instance terminal. */
static companion_s3_target_take_result_t finish_take(SemaphoreHandle_t runtime_mutex,
                                                     companion_s3_target_take_result_t result) {
    bool recovery_unlocked = unlock_recovery_or_quarantine();
    bool runtime_unlocked = give_runtime_mutex_or_quarantine(runtime_mutex);
    bool state_unlocked = unlock_state_gate_or_quarantine();

    /* A failed recovery handoff leaves dequeued ownership recorded and the
     * quarantine boundary published for completion or direct stop drain. */
    return recovery_unlocked && runtime_unlocked && state_unlocked ? result
                                                                   : COMPANION_S3_TARGET_TAKE_ERROR;
}

companion_s3_target_take_result_t
companion_s3_lan_http_server_take_intent(uint8_t *intent_frame, size_t intent_frame_capacity,
                                         size_t *intent_frame_length, uint32_t *request_id) {
    pending_intent_t pending;
    QueueHandle_t queue;
    SemaphoreHandle_t runtime_mutex;
    companion_s3_lan_http_runtime_t *runtime;
    BaseType_t queue_has_item;
    bool admission_current;

    if (intent_frame == NULL || intent_frame_length == NULL || request_id == NULL) {
        return COMPANION_S3_TARGET_TAKE_ERROR;
    }
    *intent_frame_length = 0U;
    *request_id = 0U;
    if (atomic_load(&server_context.terminal_handoff_failure)) {
        return COMPANION_S3_TARGET_TAKE_ERROR;
    }
    if (server_context.quarantined) {
        if (!lock_recovery()) {
            return COMPANION_S3_TARGET_TAKE_ERROR;
        }
        if (server_context.quarantine_drained) {
            return unlock_recovery_or_quarantine() ? COMPANION_S3_TARGET_TAKE_EMPTY
                                                   : COMPANION_S3_TARGET_TAKE_ERROR;
        }
        *request_id = server_context.ownership.taken_request_id;
        if (!unlock_recovery_or_quarantine()) {
            return COMPANION_S3_TARGET_TAKE_ERROR;
        }
        return COMPANION_S3_TARGET_TAKE_ERROR;
    }
    const lan_http_lock_result_t lock_result =
        runtime_try_lock(&runtime, &queue, &runtime_mutex, true);
    if (lock_result != LAN_HTTP_LOCK_ACQUIRED) {
        return lock_result == LAN_HTTP_LOCK_BUSY ? COMPANION_S3_TARGET_TAKE_BUSY
                                                 : COMPANION_S3_TARGET_TAKE_ERROR;
    }
    if (!lock_recovery()) {
        const bool retryable = !atomic_load(&server_context.terminal_handoff_failure) &&
                               !server_context.quarantined && server_context.recovery_mutex != NULL;
        const bool released = release_runtime_and_state(runtime_mutex);
        return retryable && released ? COMPANION_S3_TARGET_TAKE_BUSY
                                     : COMPANION_S3_TARGET_TAKE_ERROR;
    }
    if (server_context.quarantined) {
        return finish_take(runtime_mutex, COMPANION_S3_TARGET_TAKE_ERROR);
    }
    if (server_context.ownership.malformed_request_pending) {
        return finish_take(runtime_mutex, COMPANION_S3_TARGET_TAKE_ERROR);
    }
    if (server_context.ownership.taken_request_id != 0U) {
        *request_id = server_context.ownership.taken_request_id;
        return finish_take(runtime_mutex, COMPANION_S3_TARGET_TAKE_ERROR);
    }
    queue_has_item = xQueuePeek(queue, &pending, 0U);
    if (queue_has_item != pdTRUE) {
        return finish_take(runtime_mutex, COMPANION_S3_TARGET_TAKE_EMPTY);
    }
    if (pending.request_id == 0U) {
        if (xQueueReceive(queue, &pending, 0U) != pdTRUE) {
            return finish_take(runtime_mutex, COMPANION_S3_TARGET_TAKE_ERROR);
        }
        record_malformed_request(&pending, runtime);
        if (!acknowledge_malformed_request(runtime)) {
            atomic_store(&server_context.stopping, true);
            atomic_store(&server_context.quarantined, true);
        }
        return finish_take(runtime_mutex, COMPANION_S3_TARGET_TAKE_ERROR);
    }
    if (pending.length != COMPANION_UART_INTENT_FRAME_SIZE) {
        /* A malformed item cannot be forwarded, but a valid request ID still
         * owns its reservation. Transfer that ownership to completion before
         * reporting the malformed frame so the runtime can release it. */
        if (xQueueReceive(queue, &pending, 0U) != pdTRUE) {
            return finish_take(runtime_mutex, COMPANION_S3_TARGET_TAKE_ERROR);
        }
        *intent_frame_length = pending.length;
        *request_id = pending.request_id;
        ownership_record_taken(&server_context.ownership, pending.request_id,
                               pending.admission_generation, pending.reservation_required);
        return finish_take(runtime_mutex, COMPANION_S3_TARGET_TAKE_ERROR);
    }
    if (intent_frame_capacity < pending.length) {
        return finish_take(runtime_mutex, COMPANION_S3_TARGET_TAKE_ERROR);
    }
    /* The generation is sampled at the dequeue boundary. A queued item from
     * an older admission fact set is returned as an owned error so the caller
     * can release its reservation instead of forwarding stale intent. */
    admission_current = pending.admission_generation == runtime->admission_generation;
    if (xQueueReceive(queue, &pending, 0U) != pdTRUE) {
        return finish_take(runtime_mutex, COMPANION_S3_TARGET_TAKE_ERROR);
    }
    (void)memcpy(intent_frame, pending.frame, pending.length);
    *intent_frame_length = pending.length;
    *request_id = pending.request_id;
    ownership_record_taken(&server_context.ownership, pending.request_id,
                           pending.admission_generation, pending.reservation_required);
    ESP_LOGI(TAG, "Intent queue dequeued request=%lu generation=%lu current=%lu result=%s",
             (unsigned long)pending.request_id, (unsigned long)pending.admission_generation,
             (unsigned long)runtime->admission_generation, admission_current ? "taken" : "stale");
    return finish_take(runtime_mutex, admission_current ? COMPANION_S3_TARGET_TAKE_TAKEN
                                                        : COMPANION_S3_TARGET_TAKE_ERROR);
}

/* Completion may arrive after quarantine or HTTP detachment. Recovery state is
 * always serialized by recovery_mutex. On a live server, completion takes
 * state_gate, then runtime_mutex, and then recovery_mutex, matching the normal
 * adapter operation order; it never waits for runtime_mutex while holding
 * recovery_mutex.
 * No caller may release a runtime reservation or clear an ownership token
 * outside this boundary. */
bool companion_s3_lan_http_server_complete(uint32_t request_id) {
    QueueHandle_t queue;
    SemaphoreHandle_t runtime_mutex;
    companion_s3_lan_http_runtime_t *runtime;
    lan_http_ownership_state_t ownership_snapshot;

    if (request_id == 0U || atomic_load(&server_context.terminal_handoff_failure)) {
        return false;
    }
    if (!lock_recovery()) {
        return false;
    }
    if (server_context.ownership.retired_request_pending &&
        request_id == server_context.ownership.retired_request_id) {
        const uint32_t retired_generation = server_context.ownership.retired_admission_generation;
        server_context.ownership.retired_request_id = 0U;
        server_context.ownership.retired_admission_generation = 0U;
        server_context.ownership.retired_request_pending = false;
        if (!unlock_recovery_or_quarantine()) {
            server_context.ownership.retired_request_id = request_id;
            server_context.ownership.retired_admission_generation = retired_generation;
            server_context.ownership.retired_request_pending = true;
            return false;
        }
        return true;
    }
    if (server_context.quarantined) {
        if (server_context.runtime == NULL ||
            server_context.ownership.taken_request_id != request_id ||
            !acknowledge_taken_request(server_context.runtime)) {
            (void)unlock_recovery_or_quarantine();
            return false;
        }
        ownership_snapshot = server_context.ownership;
        clear_taken_request();
        if (!unlock_recovery_or_quarantine()) {
            server_context.ownership = ownership_snapshot;
            atomic_store(&server_context.stopping, true);
            atomic_store(&server_context.quarantined, true);
            return false;
        }
        return true;
    }
    if (!unlock_recovery_or_quarantine()) {
        return false;
    }
    if (!runtime_lock(&runtime, &queue, &runtime_mutex, true)) {
        return false;
    }
    (void)queue;
    if (!lock_recovery()) {
        (void)give_runtime_mutex_or_quarantine(runtime_mutex);
        (void)unlock_state_gate_or_quarantine();
        return false;
    }

    /* Stop may have retired this request after the initial recovery probe but
     * before completion acquired runtime_mutex. Keep both tokens until the
     * runtime mutex is returned, then acknowledge them atomically. */
    if (server_context.ownership.retired_request_pending &&
        request_id == server_context.ownership.retired_request_id) {
        ownership_snapshot = server_context.ownership;
        if (!give_runtime_mutex_or_quarantine(runtime_mutex)) {
            (void)unlock_recovery_or_quarantine();
            (void)unlock_state_gate_or_quarantine();
            return false;
        }
        clear_taken_request();
        server_context.ownership.retired_request_id = 0U;
        server_context.ownership.retired_admission_generation = 0U;
        server_context.ownership.retired_request_pending = false;
        if (!unlock_recovery_or_quarantine()) {
            server_context.ownership = ownership_snapshot;
            atomic_store(&server_context.stopping, true);
            atomic_store(&server_context.quarantined, true);
            (void)unlock_state_gate_or_quarantine();
            return false;
        }
        if (!unlock_state_gate_or_quarantine()) {
            return false;
        }
        return true;
    }

    /* Quarantine can be published while a normal completion is waiting for
     * runtime_mutex. Use the same recovery transaction once the lock is held. */
    if (server_context.quarantined) {
        if (server_context.runtime == NULL ||
            server_context.ownership.taken_request_id != request_id ||
            !acknowledge_taken_request(server_context.runtime)) {
            (void)give_runtime_mutex_or_quarantine(runtime_mutex);
            (void)unlock_recovery_or_quarantine();
            (void)unlock_state_gate_or_quarantine();
            return false;
        }
        if (!give_runtime_mutex_or_quarantine(runtime_mutex)) {
            (void)unlock_recovery_or_quarantine();
            (void)unlock_state_gate_or_quarantine();
            return false;
        }
        ownership_snapshot = server_context.ownership;
        clear_taken_request();
        if (!unlock_recovery_or_quarantine()) {
            server_context.ownership = ownership_snapshot;
            atomic_store(&server_context.stopping, true);
            atomic_store(&server_context.quarantined, true);
            (void)unlock_state_gate_or_quarantine();
            return false;
        }
        if (!unlock_state_gate_or_quarantine()) {
            return false;
        }
        return true;
    }

    if (server_context.ownership.taken_request_id != request_id) {
        (void)unlock_recovery_or_quarantine();
        return runtime_unlock(runtime_mutex, false);
    }
    if (!server_context.ownership.taken_reservation_required) {
        /* This request never acquired a scheduler reservation. Preserve the
         * adapter-owned request ID until the mutex handoff succeeds, but do
         * not touch scheduler state. */
        if (!give_runtime_mutex_or_quarantine(runtime_mutex)) {
            (void)unlock_recovery_or_quarantine();
            (void)unlock_state_gate_or_quarantine();
            return false;
        }
        ownership_snapshot = server_context.ownership;
        clear_taken_request();
        if (!unlock_recovery_or_quarantine()) {
            server_context.ownership = ownership_snapshot;
            atomic_store(&server_context.stopping, true);
            atomic_store(&server_context.quarantined, true);
            (void)unlock_state_gate_or_quarantine();
            return false;
        }
        if (!unlock_state_gate_or_quarantine()) {
            return false;
        }
        return true;
    }
    if (runtime->active_request_id != 0U &&
        (runtime->active_request_id != request_id ||
         !companion_s3_lan_http_runtime_release(runtime, request_id))) {
        (void)unlock_recovery_or_quarantine();
        return runtime_unlock(runtime_mutex, false);
    }
    server_context.ownership.taken_reservation_required = false;
    ownership_snapshot = server_context.ownership;
    if (!give_runtime_mutex_or_quarantine(runtime_mutex)) {
        (void)unlock_recovery_or_quarantine();
        (void)unlock_state_gate_or_quarantine();
        return false;
    }
    clear_taken_request();
    if (!unlock_recovery_or_quarantine()) {
        server_context.ownership = ownership_snapshot;
        atomic_store(&server_context.stopping, true);
        atomic_store(&server_context.quarantined, true);
        (void)unlock_state_gate_or_quarantine();
        return false;
    }
    if (!unlock_state_gate_or_quarantine()) {
        return false;
    }
    return true;
}

#endif /* COMPANION_S3_LAN_HTTP_HOST_TEST */
