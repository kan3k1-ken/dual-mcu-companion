#ifndef COMPANION_S3_COTA_TRIAL_RUNTIME_H
#define COMPANION_S3_COTA_TRIAL_RUNTIME_H

#include "joint_ota_coordinator.h"

/* Software recovery deadline per durable trial stage. This is not a measured
 * Flash/UART WCET or an extension of the two-second observation TTL. */
#define COMPANION_S3_COTA_TRIAL_STAGE_TIMEOUT_MS 600000U

typedef enum {
    COMPANION_S3_COTA_TRIAL_NO_ACTION = 0,
    COMPANION_S3_COTA_TRIAL_RECORD_BOOT,
    COMPANION_S3_COTA_TRIAL_RESTART_SELECTED,
    COMPANION_S3_COTA_TRIAL_RECORD_FAILURE,
    COMPANION_S3_COTA_TRIAL_ROLLBACK_PEER,
    COMPANION_S3_COTA_TRIAL_ROLLBACK_LOCAL,
    COMPANION_S3_COTA_TRIAL_OLD_PAIR_READY
} companion_s3_cota_trial_action_t;

typedef struct {
    uint32_t now_ms;
    uint8_t measured_boots;
    bool admission_revalidated, baseline_bound;
    bool decision_checked, decision_present;
    bool running_candidate, running_source, boot_is_running, selected_candidate_verified;
    bool rollback_possible, rollback_source_verified, rollback_floor_verified;
    bool security_verified, physical_binding_verified;
    bool peer_source_verified, peer_candidate_verified, link_healthy, stable_power, u5_safe;
    bool local_healthy, peer_healthy;
} companion_s3_cota_trial_facts_t;

typedef struct {
    uint32_t transaction, entered_ms;
    uint8_t manifest_sha256[32];
    companion_joint_ota_stage_t stage;
    bool initialized, actuation_attempted;
} companion_s3_cota_trial_runtime_t;

/* Pure selector. Its caller reconstructs exact partition and admission facts
 * from the protected target owners. The selector never performs an SDK write,
 * counts an intended restart as a boot, or authorizes rollback after DECIDE. */
companion_s3_cota_trial_action_t
companion_s3_cota_trial_runtime_poll(companion_s3_cota_trial_runtime_t *runtime,
                                     const companion_joint_ota_t *coordinator,
                                     const companion_s3_cota_trial_facts_t *facts);
/* Call immediately before the one SDK reset/rollback attempt. A returned SDK
 * failure remains uncertain; do not retry that actuation in the same boot. */
void companion_s3_cota_trial_runtime_mark_attempted(companion_s3_cota_trial_runtime_t *runtime);

#endif
