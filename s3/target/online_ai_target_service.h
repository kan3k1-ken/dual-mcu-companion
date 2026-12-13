#ifndef COMPANION_S3_ONLINE_AI_TARGET_SERVICE_H
#define COMPANION_S3_ONLINE_AI_TARGET_SERVICE_H

#include "online_ai_runtime.h"

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"

#include <stdatomic.h>

typedef enum {
    COMPANION_S3_ONLINE_AI_TARGET_SERVICE_UNAVAILABLE = 0,
    COMPANION_S3_ONLINE_AI_TARGET_SERVICE_READY,
    COMPANION_S3_ONLINE_AI_TARGET_SERVICE_FAULT
} companion_s3_online_ai_target_service_state_t;

typedef struct {
    uint32_t request_id;
    bool accepted;
} companion_s3_online_ai_target_decision_t;

typedef bool (*companion_s3_online_ai_target_availability_fn)(void *context);

typedef struct companion_s3_online_ai_target_service {
    atomic_int state;
    companion_s3_online_ai_runtime_t *runtime;
    QueueHandle_t requests;
    StaticQueue_t requests_control;
    uint8_t requests_storage[COMPANION_S3_ONLINE_AI_RUNTIME_QUEUE_CAPACITY *
                             sizeof(companion_s3_online_ai_runtime_request_t)];
    QueueHandle_t decisions;
    StaticQueue_t decisions_control;
    uint8_t decisions_storage[COMPANION_S3_ONLINE_AI_RUNTIME_QUEUE_CAPACITY *
                              sizeof(companion_s3_online_ai_target_decision_t)];
    SemaphoreHandle_t replies_mutex;
    StaticSemaphore_t replies_mutex_control;
    companion_s3_online_ai_runtime_reply_t replies[COMPANION_S3_ONLINE_AI_RUNTIME_QUEUE_CAPACITY];
    void *availability_context;
    companion_s3_online_ai_target_availability_fn availability;
} companion_s3_online_ai_target_service_t;

/* Initializes an S3-owned asynchronous boundary. The service task is its sole
 * runtime owner; HTTP handlers only submit copies and retrieve finished replies. */
bool companion_s3_online_ai_target_service_init(companion_s3_online_ai_target_service_t *service,
                                                companion_s3_online_ai_runtime_t *runtime);

/* Binds a target-owned provider readiness fact. A false result keeps the
 * service fail-closed even when its queues and runtime are initialized. */
bool companion_s3_online_ai_target_service_bind_availability(
    companion_s3_online_ai_target_service_t *service,
    companion_s3_online_ai_target_availability_fn availability, void *context);

bool companion_s3_online_ai_target_service_submit(
    companion_s3_online_ai_target_service_t *service,
    const companion_s3_online_ai_runtime_request_t *request);

/* Safe for the LAN HTTP task and the dedicated AI task to call concurrently.
 * A non-ready answer is fail-closed and the caller must not enqueue, poll, or
 * expose a stale provider result. */
bool companion_s3_online_ai_target_service_is_ready(
    const companion_s3_online_ai_target_service_t *service);

/* Called only by the owned AI FreeRTOS task, never by an HTTP handler or ISR. */
bool companion_s3_online_ai_target_service_step(companion_s3_online_ai_target_service_t *service);

/* Called by the S3 target-runtime owner after a CRC-validated U5 decision.
 * This only queues an outcome; the dedicated online-AI task owns runtime and
 * reply-cache mutation. */
bool companion_s3_online_ai_target_service_submit_u5_decision(
    companion_s3_online_ai_target_service_t *service, uint32_t request_id, bool accepted);

bool companion_s3_online_ai_target_service_take_reply(
    companion_s3_online_ai_target_service_t *service, uint32_t session_id, uint32_t request_id,
    companion_s3_online_ai_runtime_reply_t *reply);

#endif
