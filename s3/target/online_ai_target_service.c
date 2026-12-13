#include "online_ai_target_service.h"

#include <string.h>

static bool cache_reply(companion_s3_online_ai_target_service_t *service,
                        const companion_s3_online_ai_runtime_reply_t *reply) {
    if (xSemaphoreTake(service->replies_mutex, 0U) != pdTRUE) {
        return false;
    }
    for (size_t index = 0U; index < COMPANION_S3_ONLINE_AI_RUNTIME_QUEUE_CAPACITY; ++index) {
        if (!service->replies[index].valid ||
            service->replies[index].request_id == reply->request_id) {
            service->replies[index] = *reply;
            return xSemaphoreGive(service->replies_mutex) == pdTRUE;
        }
    }
    (void)xSemaphoreGive(service->replies_mutex);
    return false;
}

bool companion_s3_online_ai_target_service_is_ready(
    const companion_s3_online_ai_target_service_t *service) {
    return service != NULL &&
           atomic_load_explicit(&service->state, memory_order_acquire) ==
               COMPANION_S3_ONLINE_AI_TARGET_SERVICE_READY &&
           (service->availability == NULL || service->availability(service->availability_context));
}

bool companion_s3_online_ai_target_service_bind_availability(
    companion_s3_online_ai_target_service_t *service,
    companion_s3_online_ai_target_availability_fn availability, void *context) {
    if (service == NULL || availability == NULL ||
        atomic_load_explicit(&service->state, memory_order_acquire) ==
            COMPANION_S3_ONLINE_AI_TARGET_SERVICE_FAULT) {
        return false;
    }
    service->availability = availability;
    service->availability_context = context;
    return true;
}

bool companion_s3_online_ai_target_service_init(companion_s3_online_ai_target_service_t *service,
                                                companion_s3_online_ai_runtime_t *runtime) {
    if (service == NULL || runtime == NULL) {
        return false;
    }
    (void)memset(service, 0, sizeof(*service));
    service->runtime = runtime;
    service->requests = xQueueCreateStatic(COMPANION_S3_ONLINE_AI_RUNTIME_QUEUE_CAPACITY,
                                           sizeof(companion_s3_online_ai_runtime_request_t),
                                           service->requests_storage, &service->requests_control);
    service->decisions =
        xQueueCreateStatic(COMPANION_S3_ONLINE_AI_RUNTIME_QUEUE_CAPACITY,
                           sizeof(companion_s3_online_ai_target_decision_t),
                           service->decisions_storage, &service->decisions_control);
    service->replies_mutex = xSemaphoreCreateMutexStatic(&service->replies_mutex_control);
    if (service->requests == NULL || service->decisions == NULL || service->replies_mutex == NULL) {
        atomic_store_explicit(&service->state, COMPANION_S3_ONLINE_AI_TARGET_SERVICE_FAULT,
                              memory_order_release);
        return false;
    }
    atomic_store_explicit(&service->state, COMPANION_S3_ONLINE_AI_TARGET_SERVICE_READY,
                          memory_order_release);
    return true;
}

bool companion_s3_online_ai_target_service_submit(
    companion_s3_online_ai_target_service_t *service,
    const companion_s3_online_ai_runtime_request_t *request) {
    return service != NULL && request != NULL &&
           companion_s3_online_ai_target_service_is_ready(service) &&
           xQueueSend(service->requests, request, 0U) == pdTRUE;
}

bool companion_s3_online_ai_target_service_step(companion_s3_online_ai_target_service_t *service) {
    companion_s3_online_ai_runtime_request_t request;
    companion_s3_online_ai_runtime_reply_t reply;
    companion_s3_online_ai_target_decision_t decision;

    if (!companion_s3_online_ai_target_service_is_ready(service) || service->runtime == NULL) {
        return false;
    }
    if (xQueueReceive(service->decisions, &decision, 0U) == pdTRUE) {
        if (!companion_s3_online_ai_runtime_resolve_u5_decision(
                service->runtime, decision.request_id, decision.accepted) ||
            !companion_s3_online_ai_runtime_take_reply(service->runtime, decision.request_id,
                                                       &reply) ||
            !cache_reply(service, &reply)) {
            atomic_store_explicit(&service->state, COMPANION_S3_ONLINE_AI_TARGET_SERVICE_FAULT,
                                  memory_order_release);
            return false;
        }
        return true;
    }
    if (xQueueReceive(service->requests, &request, 0U) != pdTRUE) {
        return true;
    }
    if (companion_s3_online_ai_runtime_enqueue(service->runtime, &request) !=
            COMPANION_S3_ONLINE_AI_RUNTIME_OK ||
        !companion_s3_online_ai_runtime_step(service->runtime)) {
        atomic_store_explicit(&service->state, COMPANION_S3_ONLINE_AI_TARGET_SERVICE_FAULT,
                              memory_order_release);
        return false;
    }
    if (companion_s3_online_ai_runtime_take_reply(service->runtime, request.request_id, &reply) &&
        !cache_reply(service, &reply)) {
        atomic_store_explicit(&service->state, COMPANION_S3_ONLINE_AI_TARGET_SERVICE_FAULT,
                              memory_order_release);
        return false;
    }
    return true;
}

bool companion_s3_online_ai_target_service_submit_u5_decision(
    companion_s3_online_ai_target_service_t *service, uint32_t request_id, bool accepted) {
    const companion_s3_online_ai_target_decision_t decision = {
        .request_id = request_id,
        .accepted = accepted,
    };

    return service != NULL && request_id != 0U &&
           companion_s3_online_ai_target_service_is_ready(service) &&
           xQueueSend(service->decisions, &decision, 0U) == pdTRUE;
}

bool companion_s3_online_ai_target_service_take_reply(
    companion_s3_online_ai_target_service_t *service, uint32_t session_id, uint32_t request_id,
    companion_s3_online_ai_runtime_reply_t *reply) {
    if (service == NULL || reply == NULL || session_id == 0U || request_id == 0U ||
        !companion_s3_online_ai_target_service_is_ready(service) ||
        xSemaphoreTake(service->replies_mutex, 0U) != pdTRUE) {
        return false;
    }
    for (size_t index = 0U; index < COMPANION_S3_ONLINE_AI_RUNTIME_QUEUE_CAPACITY; ++index) {
        if (service->replies[index].valid && service->replies[index].request_id == request_id &&
            service->replies[index].session_id == session_id) {
            *reply = service->replies[index];
            service->replies[index] = (companion_s3_online_ai_runtime_reply_t){0};
            return xSemaphoreGive(service->replies_mutex) == pdTRUE;
        }
    }
    (void)xSemaphoreGive(service->replies_mutex);
    return false;
}
