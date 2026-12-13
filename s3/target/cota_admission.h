#ifndef COMPANION_S3_COTA_ADMISSION_H
#define COMPANION_S3_COTA_ADMISSION_H

#include "cota_file.h"
#include "cota_trust_nvs.h"
#include "joint_ota_coordinator.h"

#define COMPANION_COTA_ADMISSION_RECORD_BYTES 771U

typedef enum {
    COMPANION_COTA_ADMISSION_EMPTY = 0,
    COMPANION_COTA_ADMISSION_BOUND,
    COMPANION_COTA_ADMISSION_RETIRED,
    COMPANION_COTA_ADMISSION_ABANDONED
} companion_cota_admission_phase_t;

typedef struct {
    companion_cota_admission_phase_t phase;
    uint32_t generation, transaction_id, policy_epoch;
    companion_cota_file_id_t package;
    uint8_t policy_sha256[32];
    char environment[12], channel[12];
    companion_cota_manifest_t manifest;
    uint8_t source_sha256[2][32];
    uint32_t source_counter[2], rollback_floor[2];
} companion_cota_admission_record_t;

typedef struct {
    companion_cota_policy_t policy;
    uint8_t source_sha256[2][32];
    uint32_t source_counter[2];
} companion_cota_admission_facts_t;

typedef enum {
    COMPANION_COTA_ADMIT_SELECT,
    COMPANION_COTA_ADMIT_BEGIN,
    COMPANION_COTA_ADMIT_REVALIDATE,
    COMPANION_COTA_ADMIT_RETIRE,
    COMPANION_COTA_ADMIT_REPLACE_UNSTARTED,
    COMPANION_COTA_ADMIT_ABANDON_UNSTARTED
} companion_cota_admission_action_t;

/* Trusted single owner verifies actual source hashes/versions/counters/floors,
 * current policy/channel, administrator and power/safety, plus independent U5
 * admission and both boot-image signatures for these exact identities. BEGIN
 * additionally needs no existing transaction and both confirmed source images:
 * a binding without a journal is never permission to resume a trial. RETIRE
 * needs independently proven terminal pair and boot metadata, not just a stage.
 * REVALIDATE checks resumed boot state separately from the saved source policy.
 * REPLACE_UNSTARTED additionally requires a fresh explicit administrator SELECT,
 * empty local joint/decision/install journals, a never-attempted ADMIT owner,
 * and fresh authenticated peer proof of empty admission/install journals and
 * a confirmed U5 source with unchanged version. Either measured source hash
 * may change after maintenance; the measured S3 source/version and signed
 * candidate may change. Trust, hardware, counters and floors stay pinned.
 * No client Boolean, reentrancy or mutation of arguments is permitted. */
typedef bool (*companion_cota_admission_gate_fn)(void *context,
                                                 companion_cota_admission_action_t action,
                                                 const companion_cota_admission_record_t *before,
                                                 const companion_cota_admission_record_t *after);

typedef struct {
    companion_cota_admission_record_t records[2], candidate;
    uint8_t raw[2][COMPANION_COTA_ADMISSION_RECORD_BYTES];
    uint8_t pending[COMPANION_COTA_ADMISSION_RECORD_BYTES];
    companion_cota_policy_t policy;
    companion_cota_manifest_t checked;
    companion_cota_package_verifier_t verifier;
    const companion_cota_trust_nvs_t *trust;
    companion_cota_admission_gate_fn gate;
    void *context;
    nvs_handle_t handle;
    uint8_t active;
    bool has_handle, writable, ready, verified, selection_checking, selection_prepared;
    bool revalidation_checking;
} companion_cota_admission_t;

/* Zero-initialize. One task owns trust, binding, coordinator and immutable reader.
 * Existing encrypted NVS must contain both valid records (trusted provisioning
 * seeds identical EMPTY generation-zero records). Open never creates/repairs.
 * Missing/corrupt history fails closed. Buffers may use PSRAM; NVS requires an
 * internal-RAM stack. No per-operation allocation or new task. Public arguments
 * cannot alias private store buffers. CRC is corruption detection, not a MAC. */
bool companion_cota_admission_open(companion_cota_admission_t *store,
                                   const companion_cota_trust_nvs_t *trust,
                                   companion_cota_admission_gate_fn gate, void *context);
void companion_cota_admission_close(companion_cota_admission_t *store);
bool companion_cota_admission_status(const companion_cota_admission_t *store,
                                     companion_cota_admission_record_t *out);
bool companion_cota_admission_select(companion_cota_admission_t *store, uint32_t transaction_id,
                                     const companion_cota_file_id_t *package,
                                     const companion_cota_admission_facts_t *facts,
                                     companion_cota_read_fn read, void *context,
                                     companion_cota_workspace_t *workspace);
/* First selection can be advanced without blocking the UART owner on a whole
 * package scan. Begin parses the bounded header/signature; step hashes at most
 * COMPANION_COTA_VERIFY_STEP_BYTES and never writes NVS. After completion the
 * target must freshly recheck administrator, both measured sources, trust and
 * file identity before commit. Gate SELECT is checked around each NVS write.
 * Abort discards only volatile preparation, never a durable binding. */
bool companion_cota_admission_select_begin(companion_cota_admission_t *store,
                                           uint32_t transaction_id,
                                           const companion_cota_file_id_t *package,
                                           const companion_cota_admission_facts_t *facts,
                                           companion_cota_read_fn read, void *context,
                                           companion_cota_workspace_t *workspace);
companion_cota_result_t companion_cota_admission_select_step(companion_cota_admission_t *store,
                                                             bool *complete);
bool companion_cota_admission_select_commit(companion_cota_admission_t *store);
void companion_cota_admission_select_abort(companion_cota_admission_t *store);
/* Binding is durable first. Requires successful select/revalidate this session.
 * A failed journal write leaves the binding intact; reopen, revalidate the file
 * and reconcile physical facts before retrying this orphan boundary. */
bool companion_cota_admission_begin(companion_cota_admission_t *store, companion_joint_ota_t *owner,
                                    companion_joint_ota_save_fn save, void *context);
bool companion_cota_admission_matches(const companion_cota_admission_t *store,
                                      const companion_joint_ota_t *owner);
/* Verifies the same file and pinned source policy after reboot or reconnect.
 * Each step reads at most COMPANION_COTA_VERIFY_STEP_BYTES. The caller keeps
 * the reader open and cancels on a session boundary. No step writes NVS. */
bool companion_cota_admission_revalidate_begin(companion_cota_admission_t *store,
                                               companion_cota_read_fn read, void *context,
                                               companion_cota_workspace_t *workspace);
companion_cota_result_t companion_cota_admission_revalidate_step(companion_cota_admission_t *store,
                                                                 bool *complete);
void companion_cota_admission_revalidate_abort(companion_cota_admission_t *store);
/* Convenience for callers that do not share a time-sensitive poll loop. */
bool companion_cota_admission_revalidate(companion_cota_admission_t *store,
                                         companion_cota_read_fn read, void *context,
                                         companion_cota_workspace_t *workspace);
bool companion_cota_admission_retire(companion_cota_admission_t *store,
                                     const companion_joint_ota_t *owner);
/* Requires a target gate proving authenticated, current empty local and peer
 * journals. The old record is retained; this does not authorize installation. */
bool companion_cota_admission_abandon_unstarted(companion_cota_admission_t *store);
/* Selectors own the transaction number. An abandoned ID is never reused. */
uint32_t companion_cota_admission_next_first(const companion_cota_admission_record_t *record);

#endif
