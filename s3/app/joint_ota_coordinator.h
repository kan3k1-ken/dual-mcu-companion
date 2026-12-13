#ifndef COMPANION_S3_JOINT_OTA_COORDINATOR_H
#define COMPANION_S3_JOINT_OTA_COORDINATOR_H

#include <stdbool.h>
#include <stdint.h>

#define COMPANION_JOINT_OTA_HEALTH_MS 60000U
#define COMPANION_JOINT_OTA_MAX_HEALTH_GAP_MS 2000U
#define COMPANION_JOINT_OTA_MAX_BOOTS 3U

typedef enum {
    COMPANION_JOINT_OTA_VERIFIED = 0,
    COMPANION_JOINT_OTA_WAIT_POWER,
    COMPANION_JOINT_OTA_S3_TRIAL,
    COMPANION_JOINT_OTA_U5_TRANSFER,
    COMPANION_JOINT_OTA_U5_TRIAL,
    COMPANION_JOINT_OTA_HEALTH,
    COMPANION_JOINT_OTA_CONFIRM,
    COMPANION_JOINT_OTA_COMPLETED,
    COMPANION_JOINT_OTA_ROLLBACK,
    COMPANION_JOINT_OTA_REVERTED,
    COMPANION_JOINT_OTA_CANCELLED,
    COMPANION_JOINT_OTA_MAINTENANCE,
    /* A reset interrupted durable CONFIRM. It remains restricted, but the
     * origin is retained for exact decision/boot-state reconciliation. */
    COMPANION_JOINT_OTA_CONFIRM_RECOVERY
} companion_joint_ota_stage_t;

typedef enum {
    COMPANION_JOINT_OTA_INSTALL,
    COMPANION_JOINT_OTA_POWER_READY,
    COMPANION_JOINT_OTA_S3_BOOT,
    COMPANION_JOINT_OTA_S3_READY,
    COMPANION_JOINT_OTA_U5_STAGED,
    COMPANION_JOINT_OTA_U5_BOOT,
    COMPANION_JOINT_OTA_U5_READY,
    COMPANION_JOINT_OTA_HEALTH_SAMPLE,
    COMPANION_JOINT_OTA_CONFIRM_ACK,
    COMPANION_JOINT_OTA_FAIL,
    COMPANION_JOINT_OTA_OLD_PAIR_READY,
    COMPANION_JOINT_OTA_CANCEL,
    COMPANION_JOINT_OTA_S3_CONFIRMED,
    COMPANION_JOINT_OTA_FINALIZE_ACK,
    /* Post-activation observation only; never an INSTALL or confirmation grant. */
    COMPANION_JOINT_OTA_SUCCESSOR_PAIR_READY
} companion_joint_ota_event_kind_t;

typedef struct {
    uint8_t manifest_sha256[32];
    uint32_t transaction_id;
    uint32_t sequence;
    companion_joint_ota_stage_t stage;
    uint8_t s3_boots, u5_boots;
} companion_joint_ota_record_t;

/* Trusted adapter facts, never a client JSON authorization claim. The adapter
 * verifies exact image hashes/version pairs against record.manifest_sha256.
 * healthy includes all peripherals available before installation. */
typedef struct {
    uint32_t transaction_id, sequence, now_ms;
    companion_joint_ota_event_kind_t kind;
    bool authorized, u5_safe, stable_power;
    bool s3_candidate_verified, u5_candidate_verified;
    bool old_pair_verified, transitional_pair_verified, new_pair_verified;
    bool s3_healthy, u5_healthy, link_healthy;
    bool s3_confirmed, u5_confirmed;
    bool exact_decision, s3_floor_reconciled, u5_floor_reconciled;
} companion_joint_ota_event_t;

/* Must durably commit and read back the redundant journal before returning
 * true. Stage/boot-count changes are persisted; HEALTH observations and their
 * sequences are volatile until CONFIRM. Adapters must discard queued events
 * across restart and reconstruct fresh facts; sequence is not a security nonce.
 * These are logical records, not a serialized on-flash ABI. */
typedef bool (*companion_joint_ota_save_fn)(void *context,
                                            const companion_joint_ota_record_t *record);
typedef struct {
    companion_joint_ota_record_t record;
    companion_joint_ota_save_fn save;
    void *context;
    uint32_t healthy_since_ms, last_health_ms;
    bool health_active, initialized, faulted;
} companion_joint_ota_t;

bool companion_joint_ota_begin(companion_joint_ota_t *owner,
                               const companion_joint_ota_record_t *verified_package,
                               companion_joint_ota_save_fn save, void *context);
/* Only pass a record authenticated/validated by the journal adapter. Recovery
 * always discards the volatile health window; interrupted CONFIRM becomes a
 * restricted, durable recovery stage and never silently resumes eligibility. */
bool companion_joint_ota_restore(companion_joint_ota_t *owner,
                                 const companion_joint_ota_record_t *record,
                                 companion_joint_ota_save_fn save, void *context);
bool companion_joint_ota_step(companion_joint_ota_t *owner,
                              const companion_joint_ota_event_t *event);
bool companion_joint_ota_restricted(const companion_joint_ota_t *owner);

#endif
