#ifndef COMPANION_U5_COTA_ADMISSION_TARGET_H
#define COMPANION_U5_COTA_ADMISSION_TARGET_H

#include "companion_cota_runtime.h"
#include "u5_cota_admission_journal.h"
#include "u5_cota_trust_policy.h"
#include "u5_ota_image_confirmation.h"
#include "u5_ota_rollback_counter.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdatomic.h>
#include <stdint.h>

#include <tinycrypt/sha256.h>

#define COMPANION_U5_COTA_TARGET_HARDWARE_BYTES 65U
#define COMPANION_U5_COTA_TARGET_VERSION_BYTES 65U

typedef struct {
    uint16_t header_size;
    uint16_t protected_tlv_size;
    uint32_t image_size;
    uint8_t version_major;
    uint8_t version_minor;
    uint16_t version_revision;
    uint32_t version_build;
} companion_u5_cota_mcuboot_header_view_t;

typedef bool (*companion_u5_cota_primary_read_fn)(void *context, uint32_t offset, uint8_t *bytes,
                                                  size_t length);

typedef enum {
    COMPANION_U5_COTA_MEASURE_IDLE = 0,
    COMPANION_U5_COTA_MEASURE_SCAN,
    COMPANION_U5_COTA_MEASURE_HASH,
    COMPANION_U5_COTA_MEASURE_VERIFY,
    COMPANION_U5_COTA_MEASURE_READY,
    COMPANION_U5_COTA_MEASURE_FAILED,
} companion_u5_cota_measure_state_t;

typedef struct {
    companion_u5_cota_primary_read_fn read;
    void *context;
    struct tc_sha256_state_struct sha;
    companion_u5_cota_mcuboot_header_view_t header_view;
    uint8_t header[32];
    uint8_t protected_tlv[4];
    uint8_t regular_tlv[4];
    uint8_t digest[32];
    uint32_t signed_image_bytes;
    uint32_t scan_offset;
    uint32_t scan_end;
    uint32_t counter_offset;
    uint32_t hashed_bytes;
    uint32_t security_counter;
    companion_u5_cota_measure_state_t state;
    bool counter_found;
} companion_u5_cota_primary_measurement_t;

typedef struct {
    char hardware[COMPANION_U5_COTA_TARGET_HARDWARE_BYTES];
    char version[COMPANION_U5_COTA_TARGET_VERSION_BYTES];
    uint8_t image_hash[COMPANION_U5_COTA_HASH_BYTES];
    uint32_t security_counter;
    uint32_t rollback_floor;
    bool confirmed;
    bool candidate_running;
    bool valid;
} companion_u5_cota_image_facts_t;

typedef bool (*companion_u5_cota_local_facts_fn)(void *context,
                                                 companion_u5_cota_image_facts_t *facts);
typedef bool (*companion_u5_cota_peer_facts_fn)(void *context,
                                                const companion_u5_cota_manifest_t *manifest,
                                                companion_u5_cota_image_facts_t *facts);
typedef bool (*companion_u5_cota_peer_facts_bound_fn)(void *context,
                                                      const u5_cota_admit_selection_t *selection,
                                                      const companion_u5_cota_manifest_t *manifest,
                                                      companion_u5_cota_image_facts_t *facts);
typedef bool (*companion_u5_cota_pretrial_baseline_fn)(const void *context, uint32_t *mask);

/* All storage pointers are optional only for the target build, where the
 * adapter resolves the protected U5 Flash adapters. Host tests must provide
 * every storage pointer so no target address is dereferenced. The policy and
 * peer callback are deliberately required for a bindable runtime. */
typedef struct {
    const companion_u5_cota_trust_storage_t *trust_storage;
    const companion_u5_ota_rollback_storage_t *rollback_storage;
    const companion_u5_cota_admission_storage_t *admission_storage;
    const companion_u5_cota_policy_t *policy;
    companion_u5_cota_workspace_t *workspace;
    companion_u5_cota_local_facts_fn read_local_facts;
    void *local_context;
    companion_u5_cota_peer_facts_fn read_peer_facts;
    companion_u5_cota_peer_facts_bound_fn read_peer_facts_bound;
    void *peer_context;
    companion_u5_cota_pretrial_baseline_fn read_pretrial_baseline;
    const void *pretrial_baseline_context;
    uint32_t deadline_ms;
    uint32_t read_timeout_ms;
} companion_u5_cota_admission_target_config_t;

typedef enum {
    COMPANION_U5_COTA_TARGET_UNINITIALIZED = 0,
    COMPANION_U5_COTA_TARGET_TRUST_UNAVAILABLE,
    COMPANION_U5_COTA_TARGET_ROLLBACK_UNAVAILABLE,
    COMPANION_U5_COTA_TARGET_JOURNAL_UNAVAILABLE,
    COMPANION_U5_COTA_TARGET_POLICY_UNAVAILABLE,
    COMPANION_U5_COTA_TARGET_LOCAL_FACTS_UNAVAILABLE,
    COMPANION_U5_COTA_TARGET_PEER_FACTS_UNAVAILABLE,
    COMPANION_U5_COTA_TARGET_READY,
} companion_u5_cota_admission_target_status_t;

typedef struct {
    bool initialized;
    bool bindable;
    bool source_policy_allowed;
    companion_u5_cota_admission_target_status_t status;
    companion_u5_cota_trust_state_t trust;
    companion_u5_ota_rollback_counter_t rollback;
    companion_u5_cota_admission_state_t journal;
    companion_u5_cota_admission_load_result_t journal_result;
    companion_u5_cota_policy_t policy;
    uint8_t policy_sha256[COMPANION_U5_COTA_HASH_BYTES];
    companion_u5_cota_workspace_t *workspace;
    companion_u5_cota_image_facts_t local_facts;
    const companion_u5_cota_trust_storage_t *trust_storage;
    const companion_u5_ota_rollback_storage_t *rollback_storage;
    const companion_u5_cota_admission_storage_t *admission_storage;
    companion_u5_cota_local_facts_fn read_local_facts;
    void *local_context;
    companion_u5_cota_peer_facts_fn read_peer_facts;
    companion_u5_cota_peer_facts_bound_fn read_peer_facts_bound;
    void *peer_context;
    companion_u5_cota_pretrial_baseline_fn read_pretrial_baseline;
    const void *pretrial_baseline_context;
    uint32_t deadline_ms;
    uint32_t read_timeout_ms;
    companion_u5_cota_manifest_t pending_manifest;
    companion_u5_cota_image_facts_t pending_local_facts;
    companion_u5_cota_image_facts_t pending_peer_facts;
    u5_cota_admit_selection_t pending_selection;
    uint8_t pending_body[U5_COTA_ADMIT_BODY_BYTES];
    bool pending_valid;
} companion_u5_cota_admission_target_t;

typedef bool (*companion_u5_cota_image_state_fn)(void *context,
                                                 companion_u5_ota_image_state_t *state);
typedef int (*companion_u5_cota_swap_type_fn)(void *context);

typedef enum {
    COMPANION_U5_COTA_SNAPSHOT_DIAG_NONE = 0U,
    COMPANION_U5_COTA_SNAPSHOT_DIAG_MEASUREMENT_PENDING = 1U,
    COMPANION_U5_COTA_SNAPSHOT_DIAG_MEASUREMENT_FAILED = 2U,
    COMPANION_U5_COTA_SNAPSHOT_DIAG_IMAGE_STATE_READ = 3U,
    COMPANION_U5_COTA_SNAPSHOT_DIAG_IMAGE_STATE_UNCONFIRMED = 4U,
    COMPANION_U5_COTA_SNAPSHOT_DIAG_TRUST_READ = 5U,
    COMPANION_U5_COTA_SNAPSHOT_DIAG_ROLLBACK_READ = 6U,
    COMPANION_U5_COTA_SNAPSHOT_DIAG_TRUST_HASH = 7U,
    COMPANION_U5_COTA_SNAPSHOT_DIAG_VERSION = 8U,
    COMPANION_U5_COTA_SNAPSHOT_DIAG_INSTALL_OWNER = 9U,
    COMPANION_U5_COTA_SNAPSHOT_DIAG_SOURCE_BINDING = 10U,
    COMPANION_U5_COTA_SNAPSHOT_DIAG_ADMISSION_JOURNAL = 11U,
    COMPANION_U5_COTA_SNAPSHOT_DIAG_SOURCE_STATE = 12U,
    COMPANION_U5_COTA_SNAPSHOT_DIAG_INSTALL_JOURNAL = 13U,
    COMPANION_U5_COTA_SNAPSHOT_DIAG_COUNTER_RELATION = 14U,
    COMPANION_U5_COTA_SNAPSHOT_DIAG_TRUST_GENERATION = 15U,
    COMPANION_U5_COTA_SNAPSHOT_DIAG_TRUST_BINDING = 16U,
    COMPANION_U5_COTA_SNAPSHOT_DIAG_ROLLBACK_BINDING = 17U,
    COMPANION_U5_COTA_SNAPSHOT_DIAG_LOCAL_IDENTITY = 18U,
    COMPANION_U5_COTA_SNAPSHOT_DIAG_SNAPSHOT_VALIDATION = 19U,
    COMPANION_U5_COTA_SNAPSHOT_DIAG_REQUEST_CONTEXT_INVALID = 20U,
    COMPANION_U5_COTA_SNAPSHOT_DIAG_JOINT_DECISION_BINDING = 21U
} companion_u5_cota_snapshot_diagnostic_t;

#ifdef COMPANION_U5_USB_RECOVERY_FROM_SHA256
typedef enum {
    COMPANION_U5_USB_RECOVERY_CHECKING = 1,
    COMPANION_U5_USB_RECOVERY_READY,
    COMPANION_U5_USB_RECOVERY_RESET_REQUIRED,
    COMPANION_U5_USB_RECOVERY_PERSISTENT,
    COMPANION_U5_USB_RECOVERY_REFUSED,
} companion_u5_usb_recovery_status_t;
#endif

typedef struct {
    companion_u5_cota_primary_measurement_t measurement;
    companion_u5_cota_install_recovery_t candidate_recovery;
    companion_u5_cota_admission_target_t *admission;
    companion_u5_cota_install_owner_t *candidate_owner;
    companion_u5_cota_image_state_fn read_image_state;
    void *image_state_context;
    companion_u5_cota_swap_type_fn read_swap_type;
    void *swap_type_context;
    bool initialized;
    bool candidate_recorded;
    bool candidate_fault;
    uint8_t diagnostic;
    atomic_uchar last_failure_diagnostic;
    companion_u5_cota_trust_state_t scratch_trust;
    companion_u5_cota_admission_state_t scratch_admission;
#ifdef COMPANION_U5_USB_RECOVERY_FROM_SHA256
    companion_u5_cota_primary_measurement_t usb_recovery_predecessor;
    uint32_t usb_recovery_floor;
    uint32_t usb_recovery_last_sample_at_ms;
    uint32_t usb_recovery_healthy_since_ms;
    companion_u5_usb_recovery_status_t usb_recovery_status;
#endif
} companion_u5_cota_snapshot_target_t;

#ifdef COMPANION_U5_USB_RECOVERY_FROM_SHA256
void companion_u5_cota_usb_recovery_step(companion_u5_cota_snapshot_target_t *target,
                                         const char predecessor_sha256[65], uint32_t now_ms,
                                         bool safe_and_quiet);
#endif

bool companion_u5_cota_snapshot_target_install_resume(void *context, uint32_t transaction,
                                                      const companion_u5_cota_snapshot_t *peer,
                                                      companion_u5_cota_image_identity_t *identity);
bool companion_u5_cota_snapshot_target_trial_resume(void *context, uint32_t transaction,
                                                    const companion_u5_cota_snapshot_t *peer,
                                                    companion_u5_cota_image_identity_t *identity);

typedef struct {
    companion_u5_cota_admission_target_t *admission;
    companion_u5_cota_snapshot_target_t *snapshot;
} companion_u5_cota_source_policy_context_t;

/* Read-only bootstrap callbacks for the existing serialized runtime. They
 * never accept peer keys or provision records. A valid pre-install admission
 * permits only an exact source-pair rebind; candidates and corrupt or changed
 * durable records cannot initialize a source-pair policy. */
bool companion_u5_cota_source_policy_ready(void *context);
bool companion_u5_cota_source_policy_prepare(void *context,
                                             const companion_u5_cota_snapshot_t *peer,
                                             const u5_cota_snapshot_provenance_t *provenance,
                                             uint32_t now_ms,
                                             companion_cota_runtime_admit_config_t *config);

/* Decode the packed MCUboot header without relying on native struct layout. */
bool companion_u5_cota_admission_target_parse_mcuboot_header(
    const uint8_t header[32], companion_u5_cota_mcuboot_header_view_t *view);

/* Returns the exact bytes emitted by imgtool for an unpadded signed image:
 * header, payload, protected TLVs and regular TLVs. The trailer is excluded. */
bool companion_u5_cota_admission_target_signed_image_bytes(
    const companion_u5_cota_mcuboot_header_view_t *header, const uint8_t protected_tlv[4],
    const uint8_t regular_tlv[4], uint32_t slot_bytes, uint32_t *signed_image_bytes);

/* begin reads only the fixed image/TLV headers. Each step reads at most 512
 * Primary bytes, including protected-TLV scanning and final metadata recheck.
 * The caller owns task-context scheduling; no Flash write is performed. */
bool companion_u5_cota_primary_measurement_begin(
    companion_u5_cota_primary_measurement_t *measurement, companion_u5_cota_primary_read_fn read,
    void *context);
bool companion_u5_cota_primary_measurement_step(
    companion_u5_cota_primary_measurement_t *measurement);
bool companion_u5_cota_primary_measurement_result(
    const companion_u5_cota_primary_measurement_t *measurement, uint32_t *image_bytes,
    uint8_t image_sha256[COMPANION_U5_COTA_HASH_BYTES], uint32_t *security_counter,
    companion_u5_cota_mcuboot_header_view_t *header_view);

/* Reads a complete signed image from Primary, including regular TLVs but not
 * the trailer. Unlike local admission facts, a valid unconfirmed candidate is
 * returned so post-swap trial recovery can identify it. */
bool companion_u5_cota_admission_target_read_running_image_identity(
    uint32_t *image_bytes, uint8_t image_sha256[COMPANION_U5_COTA_HASH_BYTES],
    uint32_t *security_counter, companion_u5_ota_image_state_t *confirmation_state);

/* Target-owned read-only MCUboot fact source. It returns false for a direct
 * development image, missing header/TLV, or an unconfirmed primary image. */
bool companion_u5_cota_admission_target_read_local_facts(void *context,
                                                         companion_u5_cota_image_facts_t *facts);

/* Initialize from already-protected records and actual target facts. This
 * routine never provisions trust, repairs a record, or invents metadata. */
bool companion_u5_cota_admission_target_init(
    companion_u5_cota_admission_target_t *target,
    const companion_u5_cota_admission_target_config_t *config);

bool companion_u5_cota_admission_target_is_ready(
    const companion_u5_cota_admission_target_t *target);

/* Produce the existing runtime binding only when every local and peer source
 * needed for VERIFIED is present. */
bool companion_u5_cota_admission_target_runtime_config(
    companion_u5_cota_admission_target_t *target, companion_cota_runtime_admit_config_t *config);

void companion_u5_cota_admission_target_abort(void *context);

/* Initialize once in the owning task. A missing development-image header
 * leaves measurement unavailable without preventing the rest of boot. */
bool companion_u5_cota_snapshot_target_init(companion_u5_cota_snapshot_target_t *target,
                                            companion_u5_cota_admission_target_t *admission,
                                            companion_u5_cota_primary_read_fn read_primary,
                                            void *primary_context,
                                            companion_u5_cota_image_state_fn read_image_state,
                                            void *image_state_context);
/* Bind the already initialized install owner without granting IMAGE request
 * authority. The recovered trial is checked against measured Primary and CJD1. */
bool companion_u5_cota_snapshot_target_bind_candidate(companion_u5_cota_snapshot_target_t *target,
                                                      companion_u5_cota_install_owner_t *owner);
bool companion_u5_cota_snapshot_target_bind_swap_type(companion_u5_cota_snapshot_target_t *target,
                                                      companion_u5_cota_swap_type_fn read_swap_type,
                                                      void *context);
/* One bounded Primary or journal recovery step per runtime poll. The only
 * write is the owner-guarded candidate boot record after measured binding. */
void companion_u5_cota_snapshot_target_step(companion_u5_cota_snapshot_target_t *target);
/* Transaction zero reads only a confirmed source with empty admission/install
 * journals. A nonzero transaction reads its exact durable binding; a candidate
 * requires this boot's journaled measured-Primary attempt. */
bool companion_u5_cota_snapshot_target_read(void *context, uint32_t transaction, uint32_t now_ms,
                                            companion_u5_cota_snapshot_t *snapshot);
uint8_t companion_u5_cota_snapshot_target_peer_error_class(void *context);
bool companion_u5_cota_snapshot_target_read_durable_state(void *context, uint8_t *response,
                                                          size_t capacity, size_t *length);

#endif
