#ifndef COMPANION_S3_COTA_S3_ACTIVATION_BINDING_H
#define COMPANION_S3_COTA_S3_ACTIVATION_BINDING_H

#include "joint_ota_coordinator.h"

#include <stdbool.h>
#include <stdint.h>

/* These facts are supplied by serialized target owners. This helper only
 * assembles an event and never selects a boot partition or resets the board. */
typedef struct {
    uint32_t transaction_id;
    uint32_t now_ms;
    bool candidate_staged;
    bool physical_binding_verified;
    bool stable_power;
    bool u5_safe;
    bool s3_candidate_verified;
    bool transitional_pair_verified;
    bool link_healthy;
} companion_s3_cota_s3_activation_facts_t;

/* Produce one S3_BOOT event for a candidate that is ready for activation. All
 * physical and paired-board predicates are mandatory and fail closed. */
bool companion_s3_cota_s3_boot_event(const companion_joint_ota_t *coordinator,
                                     const companion_s3_cota_s3_activation_facts_t *facts,
                                     companion_joint_ota_event_t *event);

#endif
