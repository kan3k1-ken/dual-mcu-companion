#ifndef COMPANION_S3_COTA_U5_DECISION_OWNER_H
#define COMPANION_S3_COTA_U5_DECISION_OWNER_H

#include "s3_cota_decision_journal.h"
#include "s3_cota_u5_snapshot_owner.h"

#define COMPANION_S3_COTA_U5_DECISION_ID_BYTES 32U
#define COMPANION_S3_COTA_U5_DECISION_RETRY_MS 1000U

typedef struct {
    companion_s3_cota_session_owner_t *session_owner;
    uint8_t body[COMPANION_S3_COTA_DECISION_BODY_BYTES];
    uint8_t decision_sha256[COMPANION_S3_COTA_U5_DECISION_ID_BYTES];
    uint8_t session[COMPANION_S3_COTA_SESSION_BYTES];
    uint8_t response[COMPANION_S3_COTA_FRAME_BYTES];
    uint32_t transaction, sequence, requested_at_ms, acknowledged_at_ms, timeout_ms;
    bool initialized, pending, requested, acknowledged;
} companion_s3_cota_u5_decision_owner_t;

/* The caller must first re-read the exact S3 CJD1 body and digest from its
 * durable journal and independently authorize the current pair/health window.
 * This owner only transports that immutable decision on the current session. */
bool companion_s3_cota_u5_decision_owner_init(companion_s3_cota_u5_decision_owner_t *owner,
                                              companion_s3_cota_session_owner_t *session,
                                              uint32_t timeout_ms);
void companion_s3_cota_u5_decision_owner_invalidate(companion_s3_cota_u5_decision_owner_t *owner);
bool companion_s3_cota_u5_decision_owner_start(
    companion_s3_cota_u5_decision_owner_t *owner,
    const uint8_t body[COMPANION_S3_COTA_DECISION_BODY_BYTES],
    const uint8_t decision_sha256[COMPANION_S3_COTA_U5_DECISION_ID_BYTES], uint32_t now_ms);
bool companion_s3_cota_u5_decision_owner_poll(companion_s3_cota_u5_decision_owner_t *owner,
                                              uint32_t now_ms);

/* A matching DECIDE reply is only a session-bound transport observation. It
 * must not authorize S3 image confirmation or floor advancement by itself. */
bool companion_s3_cota_u5_decision_owner_response_verified(
    const companion_s3_cota_u5_decision_owner_t *owner,
    const uint8_t body[COMPANION_S3_COTA_DECISION_BODY_BYTES],
    const uint8_t decision_sha256[COMPANION_S3_COTA_U5_DECISION_ID_BYTES]);

/* Requires a subsequent fresh SNAPSHOT from the same session that reports
 * the exact durable U5 CJD1 decision and candidate identity. The caller still
 * independently checks live pair health and S3 confirmation ordering. */
bool companion_s3_cota_u5_decision_owner_peer_proven(
    const companion_s3_cota_u5_decision_owner_t *owner,
    const uint8_t body[COMPANION_S3_COTA_DECISION_BODY_BYTES],
    const uint8_t decision_sha256[COMPANION_S3_COTA_U5_DECISION_ID_BYTES],
    const companion_s3_cota_u5_snapshot_owner_t *snapshot_owner,
    const companion_s3_cota_u5_snapshot_expected_t *expected, uint32_t now_ms);

#endif
