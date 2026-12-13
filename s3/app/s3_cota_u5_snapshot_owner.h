#ifndef COMPANION_S3_COTA_U5_SNAPSHOT_OWNER_H
#define COMPANION_S3_COTA_U5_SNAPSHOT_OWNER_H

#include "s3_cota_session_owner.h"
#include "s3_cota_snapshot.h"

#define COMPANION_S3_COTA_U5_SNAPSHOT_PERIOD_MS 1000U
#define COMPANION_S3_COTA_U5_SNAPSHOT_FRESH_MS 2000U
#define COMPANION_S3_COTA_U5_TERMINAL_MAX_ATTEMPTS 3U

typedef enum {
    COMPANION_S3_COTA_U5_EXPECT_PREFLIGHT_SOURCE = 0,
    COMPANION_S3_COTA_U5_EXPECT_SOURCE = 1,
    COMPANION_S3_COTA_U5_EXPECT_CANDIDATE = 2,
    COMPANION_S3_COTA_U5_EXPECT_CONFIRMED = 3,
    COMPANION_S3_COTA_U5_EXPECT_TERMINAL_CONFIRMED = 4,
    COMPANION_S3_COTA_U5_EXPECT_TRIAL_PREDECESSOR = 5
} companion_s3_cota_u5_snapshot_phase_t;

typedef struct {
    uint32_t transaction, trust_epoch, rollback_floor;
    uint32_t source_counter, candidate_counter;
    uint8_t package_sha256[32], trust_sha256[32];
    uint8_t source_sha256[32], candidate_sha256[32], decision_sha256[32];
    char hardware[COMPANION_S3_COTA_SNAPSHOT_STRING_BYTES];
    char source_version[COMPANION_S3_COTA_SNAPSHOT_STRING_BYTES];
    char candidate_version[COMPANION_S3_COTA_SNAPSHOT_STRING_BYTES];
    companion_s3_cota_u5_snapshot_phase_t phase;
    bool require_decision;
} companion_s3_cota_u5_snapshot_expected_t;

typedef enum {
    COMPANION_S3_COTA_U5_SNAPSHOT_DIAGNOSTIC_NONE = 0,
    COMPANION_S3_COTA_U5_SNAPSHOT_DIAGNOSTIC_PEER_ERROR,
    COMPANION_S3_COTA_U5_SNAPSHOT_DIAGNOSTIC_RESPONSE_INVALID,
    COMPANION_S3_COTA_U5_SNAPSHOT_DIAGNOSTIC_SOURCE_MISMATCH
} companion_s3_cota_u5_snapshot_diagnostic_t;

typedef struct {
    companion_s3_cota_session_owner_t *session_owner;
    companion_s3_cota_u5_snapshot_expected_t expected;
    companion_s3_cota_snapshot_t snapshot;
    companion_s3_cota_snapshot_t diagnostic_snapshot;
    uint8_t session[COMPANION_S3_COTA_SESSION_BYTES];
    uint8_t response[COMPANION_S3_COTA_FRAME_BYTES];
    uint32_t sequence, requested_at_ms, received_at_ms, timeout_ms;
    uint16_t diagnostic_snapshot_version;
    companion_s3_cota_u5_snapshot_diagnostic_t diagnostic;
    uint8_t peer_error, terminal_attempts;
    bool initialized, pending, requested, valid, diagnostic_snapshot_present;
} companion_s3_cota_u5_snapshot_owner_t;

/* Serialized OTA task only. The transaction-zero preflight expectation comes
 * from protected local trust and fixed U5 hardware identity; active phases
 * come from locally revalidated durable admission, never from the response.
 * A preflight observation is volatile and grants no admission or Flash access. */
bool companion_s3_cota_u5_snapshot_owner_init(companion_s3_cota_u5_snapshot_owner_t *owner,
                                              companion_s3_cota_session_owner_t *session,
                                              uint32_t timeout_ms);
void companion_s3_cota_u5_snapshot_owner_invalidate(companion_s3_cota_u5_snapshot_owner_t *owner);
bool companion_s3_cota_u5_snapshot_owner_start(
    companion_s3_cota_u5_snapshot_owner_t *owner,
    const companion_s3_cota_u5_snapshot_expected_t *expected, uint32_t now_ms);
bool companion_s3_cota_u5_snapshot_owner_poll(
    companion_s3_cota_u5_snapshot_owner_t *owner,
    const companion_s3_cota_u5_snapshot_expected_t *expected, uint32_t now_ms);
/* Trial predecessor reports the conservative first-send time, not RX time. */
bool companion_s3_cota_u5_snapshot_owner_fresh(
    const companion_s3_cota_u5_snapshot_owner_t *owner,
    const companion_s3_cota_u5_snapshot_expected_t *expected, uint32_t now_ms,
    companion_s3_cota_snapshot_t *snapshot, uint32_t *received_at_ms);
bool companion_s3_cota_u5_snapshot_owner_take_diagnostic(
    companion_s3_cota_u5_snapshot_owner_t *owner,
    companion_s3_cota_u5_snapshot_diagnostic_t *diagnostic, uint8_t *peer_error);

/* Extended read-only diagnostic form. The snapshot/version outputs are
 * populated only for SOURCE_MISMATCH; NULL outputs are accepted. */
bool companion_s3_cota_u5_snapshot_owner_take_diagnostic_ex(
    companion_s3_cota_u5_snapshot_owner_t *owner,
    companion_s3_cota_u5_snapshot_diagnostic_t *diagnostic, uint8_t *peer_error,
    companion_s3_cota_snapshot_t *snapshot, uint16_t *snapshot_version);

#endif
