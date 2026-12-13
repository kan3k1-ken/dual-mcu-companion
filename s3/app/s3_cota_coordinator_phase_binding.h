#ifndef COMPANION_S3_COTA_COORDINATOR_PHASE_BINDING_H
#define COMPANION_S3_COTA_COORDINATOR_PHASE_BINDING_H

#include "joint_ota_coordinator.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint32_t transaction_id;
    uint32_t now_ms;
    bool authorized;
    bool u5_safe;
    bool stable_power;
    bool old_pair_verified;
    bool s3_candidate_verified;
    bool u5_candidate_verified;
    bool transitional_pair_verified;
    bool s3_healthy;
    bool u5_healthy;
    bool link_healthy;
} companion_s3_cota_coordinator_facts_t;

bool companion_s3_cota_install_event(const companion_joint_ota_t *coordinator,
                                     const companion_s3_cota_coordinator_facts_t *facts,
                                     companion_joint_ota_event_t *event);

bool companion_s3_cota_power_ready_event(const companion_joint_ota_t *coordinator,
                                         const companion_s3_cota_coordinator_facts_t *facts,
                                         companion_joint_ota_event_t *event);

bool companion_s3_cota_s3_ready_event(const companion_joint_ota_t *coordinator,
                                      const companion_s3_cota_coordinator_facts_t *facts,
                                      companion_joint_ota_event_t *event);

#endif
