#ifndef COMPANION_U5_COTA_INSTALL_TARGET_H
#define COMPANION_U5_COTA_INSTALL_TARGET_H

#include "u5_cota_install_owner.h"
#include "u5_cota_admission_target.h"
#include "u5_cota_rollback_owner.h"

#ifndef COMPANION_U5_COTA_INSTALL_ENABLED
#define COMPANION_U5_COTA_INSTALL_ENABLED 0
#endif

typedef struct {
    companion_u5_cota_install_fact_fn stable_power;
    companion_u5_cota_install_fact_fn safety_ok;
    void *facts_context;
    companion_u5_cota_snapshot_target_t *snapshot;
} companion_u5_cota_install_target_config_t;
typedef struct {
    companion_u5_cota_install_target_config_t config;
    companion_u5_cota_primary_measurement_t old_measurement;
    uint8_t rollback_body[U5_COTA_ADMIT_BODY_BYTES];
    bool old_verified, old_faulted;
    bool initialized;
} companion_u5_cota_install_target_t;
bool companion_u5_cota_install_target_init(companion_u5_cota_install_target_t *target,
                                           const companion_u5_cota_install_target_config_t *config,
                                           companion_u5_cota_install_owner_config_t *owner_config);
companion_u5_cota_image_error_t companion_u5_cota_install_target_read_rollback_boot(
    void *context, const uint8_t body[U5_COTA_ADMIT_BODY_BYTES], bool source_running, bool advance);
#endif
