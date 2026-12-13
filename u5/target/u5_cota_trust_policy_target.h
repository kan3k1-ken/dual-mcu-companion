#ifndef COMPANION_U5_COTA_TRUST_POLICY_TARGET_H
#define COMPANION_U5_COTA_TRUST_POLICY_TARGET_H

#include "u5_cota_trust_policy.h"

/* Returns the U5 Persistent-region adapter. It never creates a default policy. */
const companion_u5_cota_trust_storage_t *companion_u5_cota_trust_target_storage(void);

#endif
