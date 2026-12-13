#ifndef COMPANION_U5_COTA_DECISION_TARGET_H
#define COMPANION_U5_COTA_DECISION_TARGET_H

#include "companion_cota_runtime.h"
#include "u5_cota_decision_authorizer.h"
#include "u5_cota_rollback_owner.h"
#include "u5_ota_image_confirmation.h"

#define COMPANION_U5_COTA_DECISION_SNAPSHOT_INTERVAL_MS 500U
#define COMPANION_U5_COTA_DECISION_SNAPSHOT_TIMEOUT_MS 1000U

typedef bool (*companion_u5_cota_decision_health_read_fn)(void *context, uint32_t transaction,
                                                          uint32_t now_ms,
                                                          uint32_t matched_received_at_ms,
                                                          companion_u5_cota_health_t *health);
/* This callback is intentionally absent in the development image. It may
 * return true only after independently reading the protected release root,
 * peer boot-security state and board-specific physical-bus binding. A COTA
 * nonce, CRC, UART ACK or S3 payload alone cannot establish either fact. */
typedef bool (*companion_u5_cota_decision_binding_read_fn)(void *context, uint32_t transaction,
                                                           uint32_t now_ms,
                                                           bool *physical_binding_verified,
                                                           bool *release_security_verified);

typedef struct {
    companion_cota_runtime_t *runtime;
    const companion_u5_cota_admission_storage_t *storage;
    companion_cota_snapshot_read_fn read_local_snapshot;
    void *local_snapshot_context;
    companion_u5_cota_decision_health_read_fn read_local_health;
    void *local_health_context;
    companion_u5_cota_decision_binding_read_fn read_binding;
    void *binding_context;
    companion_u5_cota_rollback_boot_read_fn read_rollback_boot;
    void *rollback_boot_context;
} companion_u5_cota_decision_target_config_t;

typedef struct {
    companion_u5_cota_decision_target_config_t config;
    companion_u5_cota_decision_authorizer_t authorizer;
    companion_u5_cota_rollback_owner_t rollback;
    companion_u5_ota_image_confirmation_t image_confirmation;
    companion_u5_cota_snapshot_t local_snapshot;
    companion_u5_cota_snapshot_t peer_snapshot;
    companion_u5_cota_health_t local_health;
    uint8_t peer_wire[COMPANION_U5_COTA_SNAPSHOT_BYTES];
    uint8_t session[U5_COTA_SESSION_BYTES];
    uint32_t transaction;
    uint32_t peer_sequence;
    uint32_t peer_received_at_ms;
    uint32_t last_snapshot_started_at_ms;
    uint32_t no_admission_checked_at_ms;
    bool initialized;
    bool peer_valid;
    bool snapshot_started;
    bool no_admission_checked;
    bool image_confirmation_attempted;
    bool image_confirmation_faulted;
    bool image_confirmation_complete;
    bool image_confirmation_reconciled;
    bool floor_reset_attempted;
    uint8_t written_decision_sha256[32];
} companion_u5_cota_decision_target_t;

/* Non-generated, fixed-memory adapter called only by the serialized COTA
 * runtime task after its poll. No second UART reader, allocation or install. */
bool companion_u5_cota_decision_target_init(
    companion_u5_cota_decision_target_t *target,
    const companion_u5_cota_decision_target_config_t *config);
bool companion_u5_cota_decision_target_step(companion_u5_cota_decision_target_t *target,
                                            uint32_t now_ms);
void companion_u5_cota_decision_target_invalidate(companion_u5_cota_decision_target_t *target);

#endif
