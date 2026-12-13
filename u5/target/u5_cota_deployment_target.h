#ifndef COMPANION_U5_COTA_DEPLOYMENT_TARGET_H
#define COMPANION_U5_COTA_DEPLOYMENT_TARGET_H

#include "u5_cota_deployment.h"
#include "u5_cota_trust_policy.h"
#include "u5_cota_commission_observation.h"

bool companion_u5_cota_deployment_target_init(void);
/* Current native protection and exact reviewed MCUboot only; no pair-witness claim. */
bool companion_u5_cota_deployment_target_initial_trust(companion_u5_cota_trust_snapshot_t *initial);
/* Populate only native register/UID/boot/root evidence; no witness claim. */
bool companion_u5_cota_deployment_target_observe(
    companion_u5_cota_commission_observation_t *observation);
bool companion_u5_cota_deployment_target_read(void *context, uint32_t transaction, uint32_t now_ms,
                                              bool *physical_binding_verified,
                                              bool *release_security_verified);

#endif
