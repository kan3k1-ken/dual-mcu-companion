#ifndef COMPANION_S3_COTA_U5_ROLLBACK_OWNER_H
#define COMPANION_S3_COTA_U5_ROLLBACK_OWNER_H

#include "s3_cota_u5_trial_owner.h"

#define COMPANION_S3_COTA_U5_ROLLBACK_RETRY_MS 1000U

typedef struct {
    companion_s3_cota_session_owner_t *session_owner;
    companion_s3_cota_u5_trial_identity_t identity;
    uint8_t session[COMPANION_S3_COTA_SESSION_BYTES];
    uint8_t reset_session[COMPANION_S3_COTA_SESSION_BYTES];
    uint8_t response[COMPANION_S3_COTA_FRAME_BYTES];
    uint32_t transaction, sequence, timeout_ms, requested_at_ms, acknowledged_at_ms;
    uint8_t response_state, error;
    bool initialized, bound, requested, pending, faulted;
} companion_s3_cota_u5_rollback_owner_t;

bool companion_s3_cota_u5_rollback_owner_init(companion_s3_cota_u5_rollback_owner_t *owner,
                                              companion_s3_cota_session_owner_t *session,
                                              uint32_t timeout_ms);
/* Caller independently proves durable ROLLBACK, no decision, exact pending
 * local candidate, valid old slot/floor and fresh peer power/safety. */
bool companion_s3_cota_u5_rollback_owner_start(
    companion_s3_cota_u5_rollback_owner_t *owner, uint32_t transaction,
    const companion_s3_cota_u5_trial_identity_t *identity, uint32_t now_ms);
bool companion_s3_cota_u5_rollback_owner_poll(companion_s3_cota_u5_rollback_owner_t *owner,
                                              uint32_t now_ms);
/* Preserve the exact binding and reset-session barrier across reconnect. */
void companion_s3_cota_u5_rollback_owner_invalidate(companion_s3_cota_u5_rollback_owner_t *owner);
/* A software reconciliation deadline, not a measured reset/Flash WCET. */
bool companion_s3_cota_u5_rollback_owner_reconnect_due(
    const companion_s3_cota_u5_rollback_owner_t *owner, uint32_t now_ms);
/* This is only an ordering barrier. It never substitutes for independently
 * matched fresh exact source SNAPSHOT and HEALTH observations. */
bool companion_s3_cota_u5_rollback_owner_source_allowed(
    const companion_s3_cota_u5_rollback_owner_t *owner, uint32_t snapshot_sequence,
    uint32_t health_sequence);

#endif
