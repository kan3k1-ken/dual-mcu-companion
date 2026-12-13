#ifndef COMPANION_S3_OTA_TARGET_BACKEND_H
#define COMPANION_S3_OTA_TARGET_BACKEND_H

#include "cota_package.h"
#include "joint_ota_coordinator.h"
#include "esp_ota_ops.h"

typedef enum {
    COMPANION_S3_OTA_TARGET_OK = 0,
    COMPANION_S3_OTA_TARGET_INVALID_INPUT,
    COMPANION_S3_OTA_TARGET_NOT_BOUND,
    COMPANION_S3_OTA_TARGET_ADMISSION_REJECTED,
    COMPANION_S3_OTA_TARGET_BEGIN_FAILED,
    COMPANION_S3_OTA_TARGET_WRITE_FAILED,
    COMPANION_S3_OTA_TARGET_FINISH_FAILED,
    COMPANION_S3_OTA_TARGET_ABORT_FAILED,
    COMPANION_S3_OTA_TARGET_BOOT_PARTITION_FAILED,
    COMPANION_S3_OTA_TARGET_PACKAGE_REJECTED,
    COMPANION_S3_OTA_TARGET_TRANSACTION_REJECTED,
    COMPANION_S3_OTA_TARGET_IMAGE_REJECTED,
    COMPANION_S3_OTA_TARGET_PARTITION_REJECTED,
    COMPANION_S3_OTA_TARGET_READBACK_FAILED,
    COMPANION_S3_OTA_TARGET_SOURCE_READ_FAILED,
    COMPANION_S3_OTA_TARGET_WAIT_GATE
} companion_s3_ota_target_reason_t;

typedef enum {
    COMPANION_S3_OTA_GATE_ALLOWED = 0,
    COMPANION_S3_OTA_GATE_WAIT_PEER,
    COMPANION_S3_OTA_GATE_STATE_REJECTED,
    COMPANION_S3_OTA_GATE_CANDIDATE_REJECTED,
    COMPANION_S3_OTA_GATE_DEPLOYMENT_REJECTED,
    COMPANION_S3_OTA_GATE_AUTHORIZATION_REJECTED,
    COMPANION_S3_OTA_GATE_PEER_UNSAFE,
    COMPANION_S3_OTA_GATE_WAIT_AUTHORIZATION,
    COMPANION_S3_OTA_GATE_WAIT_PEER_SCHEDULER
} companion_s3_ota_target_gate_t;

typedef enum {
    COMPANION_S3_OTA_TARGET_IDLE = 0,
    COMPANION_S3_OTA_TARGET_VERIFYING,
    COMPANION_S3_OTA_TARGET_BEGINNING,
    COMPANION_S3_OTA_TARGET_WRITING,
    COMPANION_S3_OTA_TARGET_FINISHING,
    COMPANION_S3_OTA_TARGET_READING_BACK,
    COMPANION_S3_OTA_TARGET_READY,
    COMPANION_S3_OTA_TARGET_ACTIVATED,
    COMPANION_S3_OTA_TARGET_FAULT
} companion_s3_ota_target_state_t;

typedef struct {
    bool physical_binding_released;
    bool secure_boot_facts_verified;
    bool flash_encryption_facts_verified;
} companion_s3_ota_target_facts_t;

/* Trusted OTA owner checks current U5 safety/authorization and stable power.
 * Called before erase, each write, SDK finish and activation. A wait keeps
 * staging intact and permits no flash action. Must not re-enter or mutate
 * the backend/coordinator. */
typedef companion_s3_ota_target_gate_t (*companion_s3_ota_target_gate_fn)(void *context,
                                                                          bool activating);
/* Reads immutable deployment facts from the target-owned security adapter.
 * The callback must not consult HTTP/client state and must report false when
 * any required fact is unavailable. It is called immediately before each
 * stage/activation attempt so stale facts cannot authorize an operation. */
typedef bool (*companion_s3_ota_target_facts_fn)(void *context,
                                                 companion_s3_ota_target_facts_t *facts);

typedef struct {
    companion_s3_ota_target_facts_t facts;
    companion_s3_ota_target_gate_fn gate;
    companion_s3_ota_target_facts_fn read_facts;
    void *context;
    const esp_partition_t *partition;
    esp_ota_handle_t handle;
    companion_cota_image_t image;
    uint8_t manifest_sha256[32];
    uint32_t transaction_id, source_floor, offset;
    companion_cota_package_verifier_t verifier;
    mbedtls_sha256_context readback_hash;
    companion_cota_read_fn read;
    void *read_context;
    companion_cota_workspace_t *workspace;
    companion_s3_ota_target_state_t state;
    bool initialized, active, hashing;
} companion_s3_ota_target_backend_t;

typedef struct {
    bool accepted;
    companion_s3_ota_target_reason_t reason;
    companion_cota_result_t package_reason;
    companion_s3_ota_target_gate_t gate_reason;
} companion_s3_ota_target_result_t;

/* Zero-initialize before init. One task serializes this object and coordinator.
 * Calls require an internal-RAM task stack; never an HTTP callback or ISR.
 * Caller owns the large COTA workspace. Source and policy
 * must stay immutable. Failure after erase begins latches FAULT until trusted
 * boot recovery; init cannot silently discard an existing instance or handle. */
bool companion_s3_ota_target_backend_init(companion_s3_ota_target_backend_t *backend,
                                          const companion_s3_ota_target_facts_t *facts,
                                          companion_s3_ota_target_gate_fn gate,
                                          companion_s3_ota_target_facts_fn read_facts,
                                          void *context);

/* Requires a durable WAIT_POWER transaction created from this same signed
 * manifest and U5 admission. Fully verifies the package before any Flash write,
 * checks ESP metadata, stages only S3, ends SDK image verification and checks
 * exact readback SHA256. Accepted begin means verification started, not READY.
 * Step performs one bounded hash/read/write slice; SDK begin uses sequential
 * erase. SDK end/native verification remains blocking and requires separate
 * target timing evidence. Source/workspace remain exclusively owned until
 * READY, abort or failure. Success never changes the boot partition. */
companion_s3_ota_target_result_t companion_s3_ota_target_stage_begin(
    companion_s3_ota_target_backend_t *backend, const companion_joint_ota_t *coordinator,
    companion_cota_read_fn read, void *read_context, uint32_t package_bytes,
    const companion_cota_policy_t *policy, companion_cota_workspace_t *workspace);
/* Same staging gates, but bound to the exact outer digest and measured
 * successor anchor restored by the trusted owner. No legacy fallback. */
companion_s3_ota_target_result_t companion_s3_ota_target_stage_begin_successor(
    companion_s3_ota_target_backend_t *backend, const companion_joint_ota_t *coordinator,
    companion_cota_read_fn read, void *read_context, uint32_t package_bytes,
    const uint8_t package_sha256[32], const companion_cota_policy_t *policy,
    const struct companion_cota_successor_anchor *anchor, companion_cota_workspace_t *workspace);
companion_s3_ota_target_result_t
companion_s3_ota_target_stage_step(companion_s3_ota_target_backend_t *backend,
                                   const companion_joint_ota_t *coordinator);
bool companion_s3_ota_target_stage_in_progress(const companion_s3_ota_target_backend_t *backend);

/* Requires the same transaction durably advanced to S3_TRIAL. Rechecks the
 * candidate and safety before selecting its boot slot. Does not reboot, confirm,
 * update counters or write efuses. Any failure may require boot-state recovery. */
companion_s3_ota_target_result_t
companion_s3_ota_target_activate(companion_s3_ota_target_backend_t *backend,
                                 const companion_joint_ota_t *coordinator);

/* Releases an active SDK handle or discards an unactivated candidate. Never
 * clears a latched FAULT and refuses after boot selection. */
companion_s3_ota_target_result_t
companion_s3_ota_target_abort(companion_s3_ota_target_backend_t *backend);

#endif
