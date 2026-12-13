#ifndef COMPANION_S3_COTA_U5_HEALTH_OWNER_H
#define COMPANION_S3_COTA_U5_HEALTH_OWNER_H

#include "s3_cota_u5_snapshot_owner.h"

#ifndef COMPANION_COTA_USB_BOARD_ONLY
#define COMPANION_COTA_USB_BOARD_ONLY 0
#endif
#if COMPANION_COTA_USB_BOARD_ONLY != 0 && COMPANION_COTA_USB_BOARD_ONLY != 1
#error "COMPANION_COTA_USB_BOARD_ONLY must be 0 or 1"
#endif

#define COMPANION_S3_COTA_U5_HEALTH_BYTES 92U
#if COMPANION_COTA_USB_BOARD_ONLY
#define COMPANION_S3_COTA_U5_HEALTH_SCHEMA 2U
#define COMPANION_S3_COTA_U5_HEALTH_FACT_MASK UINT32_C(0xe7)
#else
#define COMPANION_S3_COTA_U5_HEALTH_SCHEMA 1U
#define COMPANION_S3_COTA_U5_HEALTH_FACT_MASK UINT32_C(0xff)
#endif
#define COMPANION_S3_COTA_U5_HEALTH_SCHEDULER_MASK (UINT32_C(1) << 0U)
#define COMPANION_S3_COTA_U5_HEALTH_LINK_MASK (UINT32_C(1) << 2U)
#define COMPANION_S3_COTA_U5_HEALTH_POWER_MASK (UINT32_C(1) << 3U)
#define COMPANION_S3_COTA_U5_HEALTH_MOTION_MASK (UINT32_C(1) << 4U)
#define COMPANION_S3_COTA_U5_HEALTH_PERIOD_MS 1000U
#define COMPANION_S3_COTA_U5_HEALTH_FRESH_MS 2000U

typedef struct {
    uint32_t transaction;
    uint32_t security_counter;
    uint32_t rollback_floor;
    uint8_t package_sha256[32];
    uint8_t image_sha256[32];
    uint8_t decision_sha256[32];
    /* Nonzero only for the authenticated local successor trial, never DECIDE. */
    uint8_t preparation_sha256[32];
    companion_s3_cota_u5_snapshot_phase_t phase;
} companion_s3_cota_u5_health_expected_t;

typedef struct {
    uint32_t valid_mask;
    uint32_t healthy_mask;
    uint32_t observed_at_ms;
    uint32_t security_counter;
    uint32_t rollback_floor;
    uint8_t package_sha256[32];
    uint8_t image_sha256[32];
} companion_s3_cota_u5_health_t;

typedef struct {
    companion_s3_cota_session_owner_t *session_owner;
    companion_s3_cota_u5_health_expected_t expected;
    companion_s3_cota_u5_health_t health;
    uint8_t session[COMPANION_S3_COTA_SESSION_BYTES];
    uint8_t response[COMPANION_S3_COTA_FRAME_BYTES];
    uint32_t sequence;
    uint32_t requested_at_ms;
    uint32_t received_at_ms;
    uint32_t timeout_ms;
    bool initialized;
    bool pending;
    bool requested;
    bool valid;
} companion_s3_cota_u5_health_owner_t;

/* Serialized OTA task only. Expectations come from locally revalidated admission. */
bool companion_s3_cota_u5_health_owner_init(companion_s3_cota_u5_health_owner_t *owner,
                                            companion_s3_cota_session_owner_t *session,
                                            uint32_t timeout_ms);
void companion_s3_cota_u5_health_owner_invalidate(companion_s3_cota_u5_health_owner_t *owner);
bool companion_s3_cota_u5_health_owner_start(companion_s3_cota_u5_health_owner_t *owner,
                                             const companion_s3_cota_u5_health_expected_t *expected,
                                             uint32_t now_ms);
bool companion_s3_cota_u5_health_owner_poll(companion_s3_cota_u5_health_owner_t *owner,
                                            const companion_s3_cota_u5_health_expected_t *expected,
                                            uint32_t now_ms);
bool companion_s3_cota_u5_health_owner_fresh(const companion_s3_cota_u5_health_owner_t *owner,
                                             const companion_s3_cota_u5_health_expected_t *expected,
                                             uint32_t now_ms, companion_s3_cota_u5_health_t *health,
                                             uint32_t *received_at_ms);

/* Export power/motion only from an exact, current-session HEALTH/SNAPSHOT
 * pair. Physical binding and release-security facts remain separate. */
bool companion_s3_cota_u5_health_owner_facts(
    const companion_s3_cota_u5_health_owner_t *owner,
    const companion_s3_cota_u5_snapshot_owner_t *snapshot_owner,
    const companion_s3_cota_u5_health_expected_t *expected, uint32_t now_ms,
    const companion_s3_cota_u5_snapshot_expected_t *snapshot_expected, bool *stable_power,
    bool *u5_safe, bool *u5_healthy);

/* Inputs must already be fresh and bound to the same session/snapshot.
 * These are compiled-scope operation permissions, not physical power/motion
 * facts. USB requires all retained health bits; excluded bits stay zero. */
bool companion_s3_cota_u5_health_write_permissions(const companion_s3_cota_u5_health_t *health,
                                                   bool *power_write_permitted,
                                                   bool *safe_write_permitted, bool *u5_healthy);

/* Validate the exact current-session HEALTH/SNAPSHOT pair before exporting
 * the selected scope's write permissions. Physical facts use owner_facts. */
bool companion_s3_cota_u5_health_owner_write_permissions(
    const companion_s3_cota_u5_health_owner_t *owner,
    const companion_s3_cota_u5_snapshot_owner_t *snapshot_owner,
    const companion_s3_cota_u5_health_expected_t *expected, uint32_t now_ms,
    const companion_s3_cota_u5_snapshot_expected_t *snapshot_expected, bool *power_write_permitted,
    bool *safe_write_permitted, bool *u5_healthy);

/* Both inputs must already be fresh on the same serialized session. This
 * check binds their phase and identities; it grants no power or safety fact. */
bool companion_s3_cota_u5_health_matches_snapshot(
    const companion_s3_cota_u5_health_expected_t *expected,
    const companion_s3_cota_u5_health_t *health, const companion_s3_cota_snapshot_t *snapshot);

#endif
