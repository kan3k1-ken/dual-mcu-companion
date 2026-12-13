#include "espclaw_workflow.h"

#include <stddef.h>

#define COMPANION_S3_ESPCLAW_WORKFLOW_HALF_RANGE (0x7FFFFFFFUL)

static bool capability_is_single_known(uint32_t capability) {
    return capability != 0U &&
           (capability & ~COMPANION_S3_ESPCLAW_EXTENSION_CAP_KNOWN_MASK) == 0U &&
           (capability & (capability - 1U)) == 0U;
}

static bool request_id_is_newer(uint32_t request_id, uint32_t previous_request_id) {
    const uint32_t distance = request_id - previous_request_id;

    return distance != 0U && distance < COMPANION_S3_ESPCLAW_WORKFLOW_HALF_RANGE;
}

static bool intent_is_valid(const companion_s3_espclaw_workflow_step_t *step) {
    if (step == NULL) {
        return false;
    }
    if (step->capability == COMPANION_S3_ESPCLAW_EXTENSION_CAP_HIGH_LEVEL_INTENT) {
        return step->requires_u5 && step->intent >= COMPANION_INTENT_STOP &&
               step->intent < COMPANION_INTENT_COUNT &&
               step->intent != COMPANION_INTENT_PHOTO_REQUEST &&
               step->intent != COMPANION_INTENT_SPEAK;
    }
    return !step->requires_u5 && step->intent == COMPANION_INTENT_COUNT;
}

bool companion_s3_espclaw_workflow_valid(const companion_s3_espclaw_workflow_t *workflow) {
    uint8_t index;
    uint32_t previous_request_id = 0U;

    if (workflow == NULL || workflow->workflow_id == 0U || workflow->extension_id == 0U ||
        workflow->version == 0U || workflow->step_count == 0U ||
        workflow->step_count > COMPANION_S3_ESPCLAW_WORKFLOW_MAX_STEPS ||
        workflow->reserved[0] != 0U || workflow->reserved[1] != 0U || workflow->reserved[2] != 0U) {
        return false;
    }
    for (index = 0U; index < workflow->step_count; ++index) {
        const companion_s3_espclaw_workflow_step_t *step = &workflow->steps[index];

        if (step->request_id == 0U ||
            (index > 0U && !request_id_is_newer(step->request_id, previous_request_id)) ||
            !capability_is_single_known(step->capability) ||
            companion_s3_espclaw_extension_operation_capability(step->operation) !=
                step->capability ||
            !companion_s3_espclaw_extension_operation_payload_valid(
                step->operation, step->payload_length, step->payload) ||
            !intent_is_valid(step)) {
            return false;
        }
        previous_request_id = step->request_id;
    }
    return true;
}
