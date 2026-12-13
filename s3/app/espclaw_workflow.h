#ifndef COMPANION_S3_ESPCLAW_WORKFLOW_H
#define COMPANION_S3_ESPCLAW_WORKFLOW_H

#include "espclaw_extension.h"

#include <stdbool.h>
#include <stdint.h>

#define COMPANION_S3_ESPCLAW_WORKFLOW_MAX_STEPS (8U)

/* A workflow is a signed/authorized declaration assembled by the Agent. It
 * contains no executable code, pointers, paths, credentials or peripheral
 * handles. Each step is submitted through the existing extension manager. */
typedef struct {
    uint32_t request_id;
    uint32_t capability;
    uint16_t operation;
    uint16_t payload_length;
    uint8_t payload[COMPANION_S3_ESPCLAW_EXTENSION_MAX_PAYLOAD_BYTES];
    companion_s3_espclaw_extension_quota_t usage;
    companion_intent_t intent;
    bool requires_u5;
    bool privacy_admitted;
} companion_s3_espclaw_workflow_step_t;

typedef struct {
    uint32_t workflow_id;
    uint32_t extension_id;
    uint32_t version;
    uint32_t now_ms;
    uint8_t step_count;
    uint8_t reserved[3];
    companion_s3_espclaw_workflow_step_t steps[COMPANION_S3_ESPCLAW_WORKFLOW_MAX_STEPS];
} companion_s3_espclaw_workflow_t;

typedef struct {
    bool accepted;
    uint8_t completed_steps;
    uint8_t failed_step;
    companion_s3_espclaw_extension_reason_t reason;
} companion_s3_espclaw_workflow_result_t;

/* Pure structural validation. Authorization, expiry, replay, quota and
 * owner availability remain the extension manager's responsibility. */
bool companion_s3_espclaw_workflow_valid(const companion_s3_espclaw_workflow_t *workflow);

#endif
