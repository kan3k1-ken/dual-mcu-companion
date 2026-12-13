#ifndef COMPANION_S3_COTA_U5_TRIAL_READY_BINDING_H
#define COMPANION_S3_COTA_U5_TRIAL_READY_BINDING_H

#include "joint_ota_coordinator.h"

#include <stdbool.h>
#include <stdint.h>

/* Facts are supplied by independently authenticated U5/session and target
 * providers. This adapter only validates them and constructs a coordinator
 * event; it owns no UART, Flash, reset, health-window, or journal operation. */
typedef struct {
    uint32_t transaction_id;
    uint32_t now_ms;
    bool authorized;
    bool session_established;
    bool response_received;
    bool response_identity_matches;
    bool u5_candidate_running;
    bool s3_candidate_verified;
    bool u5_candidate_verified;
    bool new_pair_verified;
    bool s3_healthy;
    bool u5_healthy;
    bool link_healthy;
    bool stable_power;
    bool u5_safe;
} companion_s3_cota_u5_trial_ready_facts_t;

bool companion_s3_cota_u5_boot_event(
    const companion_joint_ota_t *coordinator,
    const companion_s3_cota_u5_trial_ready_facts_t *facts,
    companion_joint_ota_event_t *event);

bool companion_s3_cota_u5_ready_event(
    const companion_joint_ota_t *coordinator,
    const companion_s3_cota_u5_trial_ready_facts_t *facts,
    companion_joint_ota_event_t *event);

#endif
