#ifndef COMPANION_U5_COTA_TRUST_COMMISSION_TARGET_H
#define COMPANION_U5_COTA_TRUST_COMMISSION_TARGET_H

#include "u5_cota_trust_commission.h"
#include "u5_cota_commission_observation.h"

#include <stdbool.h>

/* Task-context only after power and safety are ready; disabled in normal builds. */
companion_u5_cota_trust_commission_result_t
companion_u5_cota_trust_commission_target(bool (*effect_allowed)(void *context), void *context);

/* One task-context read-only observation; caller publishes only on success. */
bool companion_u5_cota_trust_commission_target_observe(
    companion_u5_cota_commission_observation_t *observation,
    companion_u5_cota_trust_commission_result_t result);

#endif
