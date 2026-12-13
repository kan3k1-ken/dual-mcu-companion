#ifndef COMPANION_U5_COTA_TRUST_COMMISSION_H
#define COMPANION_U5_COTA_TRUST_COMMISSION_H

#include "u5_cota_trust_policy.h"

typedef enum {
    COMPANION_U5_COTA_TRUST_COMMISSION_REFUSED = 0,
    COMPANION_U5_COTA_TRUST_COMMISSION_PRESENT,
    COMPANION_U5_COTA_TRUST_COMMISSION_PROGRAMMED
} companion_u5_cota_trust_commission_result_t;

typedef struct {
    void *context;
    bool (*authenticate)(void *context, companion_u5_cota_trust_snapshot_t *initial);
    bool (*source_ready)(void *context);
    bool (*effect_allowed)(void *context);
    bool (*read)(void *context, uint32_t address, uint8_t *bytes, size_t count);
    bool (*program)(void *context, uint32_t address, const uint8_t *bytes, size_t count);
} companion_u5_cota_trust_commission_config_t;

/* Explicit first-root maintenance; never erase or repair occupied state.
 * Valid existing policy is retained. PROGRAMMED requires a controlled reboot. */
companion_u5_cota_trust_commission_result_t
companion_u5_cota_trust_commission(const companion_u5_cota_trust_commission_config_t *config);

#endif
