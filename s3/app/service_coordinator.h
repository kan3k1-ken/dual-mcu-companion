#ifndef COMPANION_S3_SERVICE_COORDINATOR_H
#define COMPANION_S3_SERVICE_COORDINATOR_H

#include <stdbool.h>

#include "agent_state.h"
#include "provider_boundary.h"
#include "resource_scheduler.h"

typedef struct {
    bool accepted;
    companion_intent_t intent;
    companion_s3_agent_execution_t execution;
    companion_s3_agent_reason_t agent_reason;
    companion_s3_scheduler_reason_t scheduler_reason;
    companion_s3_provider_reason_t provider_reason;
    bool provider_checked;
} companion_s3_coordinator_result_t;

/*
 * Owner: S3 service task. The coordinator first admits the execution path,
 * checks the mode/service/provider cross-product and capture/high-load facts,
 * then mutates the caller-owned scheduler only for a valid mapping. A
 * cross-product rejection leaves the scheduler unchanged and never marks the
 * provider as checked. Calls are synchronous, nonblocking, and hardware-free;
 * context is task or host-test, never ISR.
 */
companion_s3_coordinator_result_t companion_s3_service_execute(
    const companion_s3_agent_state_t *agent_state, companion_s3_scheduler_state_t *scheduler_state,
    const companion_s3_agent_request_t *agent_request, companion_s3_mode_t mode,
    companion_s3_service_t service, const companion_s3_provider_request_t *provider_request);

#endif
