#ifndef COMPANION_U5_COTA_TRIAL_READY_BINDING_H
#define COMPANION_U5_COTA_TRIAL_READY_BINDING_H

#include "u5_cota_install_owner.h"
#include "u5_cota_session_owner.h"
#include "u5_ota_boot_control.h"

#include <stdbool.h>
#include <stdint.h>

#define COMPANION_U5_COTA_TRIAL_READY_MAX_GAP_MS UINT32_C(2000)

/* Facts are supplied by target-owned adapters. Transport and client fields are
 * deliberately absent so they cannot be promoted to safety or health proof. */
typedef struct {
    uint32_t transaction;
    uint32_t now_ms;
    uint32_t local_observed_at_ms;
    uint32_t peer_observed_at_ms;
    bool stable_power;
    bool safety_ok;
    bool link_healthy;
    bool runtime_healthy;
    bool pair_compatible;
} companion_u5_cota_trial_ready_facts_t;

/* True only when the existing session/install owners describe the exact
 * admitted candidate booting after a durable TRIAL arm. */
bool companion_u5_cota_u5_ready_allowed(const u5_cota_session_owner_t *session_owner,
                                        const companion_u5_cota_install_owner_t *install_owner,
                                        const companion_u5_cota_trial_ready_facts_t *facts);

/* True only for a fresh, bounded local and peer observation suitable for the
 * joint HEALTH_SAMPLE event. No health window is advanced here. */
bool companion_u5_cota_health_sample_allowed(const u5_cota_session_owner_t *session_owner,
                                             const companion_u5_cota_install_owner_t *install_owner,
                                             const companion_u5_cota_trial_ready_facts_t *facts);

/* True only after the existing boot-control owner durably prepared the exact
 * decision. This does not write the decision or confirm an image. */
bool companion_u5_cota_confirm_ack_allowed(const u5_cota_session_owner_t *session_owner,
                                           const companion_u5_cota_install_owner_t *install_owner,
                                           const companion_u5_ota_boot_control_t *boot_control,
                                           const companion_u5_cota_trial_ready_facts_t *facts);

#endif
