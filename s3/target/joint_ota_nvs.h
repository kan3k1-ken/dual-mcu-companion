#ifndef COMPANION_S3_JOINT_OTA_NVS_H
#define COMPANION_S3_JOINT_OTA_NVS_H

#include "joint_ota_journal.h"
#include "nvs.h"

typedef bool (*companion_joint_ota_write_allowed_fn)(void *context);

typedef struct {
    companion_joint_ota_journal_t journal;
    companion_joint_ota_write_allowed_fn write_allowed;
    void *context;
    const char *namespace_name;
    nvs_handle_t handle;
    uint8_t pending_slot;
    bool initialized, has_handle, writable, pending;
} companion_joint_ota_nvs_t;

/* Zero-initialize before open. NVS must already be initialized by platform boot.
 * Open/load never creates a namespace, erases NVS or writes a recovery record.
 * One OTA task owns this object, with internal RAM stack for NVS operations.
 * The synchronous write gate supplies current power/maintenance facts; it must
 * not call back into this object. No public/client Boolean authorizes writes.
 * On success bind target.journal to companion_joint_ota_journal_save. CRC/NVS
 * provide durability/corruption checks, not authentication or anti-rollback. */
bool companion_joint_ota_nvs_open(companion_joint_ota_nvs_t *target,
                                  companion_joint_ota_write_allowed_fn write_allowed, void *context,
                                  companion_joint_ota_journal_snapshot_t *snapshot);

typedef enum {
    COMPANION_JOINT_OTA_SUCCESSOR_REFUSED,
    COMPANION_JOINT_OTA_SUCCESSOR_CREATED,
    COMPANION_JOINT_OTA_SUCCESSOR_RESTORED
} companion_joint_ota_successor_seed_t;

/* Read-only. Accepts empty or the exact pre-activation lineage. A damaged,
 * different, or post-WAIT_POWER record is not an empty journal. */
bool companion_joint_ota_nvs_probe_successor(const companion_joint_ota_record_t *expected,
                                             bool *exists);

/* Read back exact S3_TRIAL, HEALTH, CONFIRM, or immediate ROLLBACK lineage.
 * No record proves native boot state or authorizes writes. The caller
 * must verify the signed package and native boot facts independently.
 * Leave snapshot unchanged on refusal. */
bool companion_joint_ota_nvs_read_successor_trial(const companion_joint_ota_record_t *expected,
                                                  companion_joint_ota_journal_snapshot_t *snapshot);

/* Bind S3_TRIAL or successor HEALTH at the independently verified generation.
 * Restore is read-only. Later events are subject to the caller's live write gate. */
bool companion_joint_ota_nvs_restore_successor_trial(companion_joint_ota_nvs_t *target,
                                                     companion_joint_ota_t *owner,
                                                     const companion_joint_ota_record_t *expected,
                                                     uint32_t measured_generation,
                                                     companion_joint_ota_write_allowed_fn permitted,
                                                     void *context);

/* The caller has remeasured both slots and proved the exact pending boot.
 * Rebind durable CONFIRM to restricted recovery in RAM with an empty window. */
bool companion_joint_ota_nvs_rebind_successor_confirm(
    companion_joint_ota_nvs_t *target, companion_joint_ota_t *owner,
    const companion_joint_ota_record_t *expected, uint32_t measured_generation,
    companion_joint_ota_write_allowed_fn permitted, void *context);

/* Caller has revalidated both preparations against the signed package in
 * the current authenticated session. Only a read-only preparation replay
 * (must_exist) may restore WAIT_POWER. No installation grant is restored.
 * S3_TRIAL and later require a boot-state reconciler. The predecessor's
 * journal is not opened by this call. */
companion_joint_ota_successor_seed_t companion_joint_ota_nvs_seed_successor(
    companion_joint_ota_nvs_t *target, companion_joint_ota_t *owner,
    const companion_joint_ota_record_t *expected, bool must_exist,
    companion_joint_ota_write_allowed_fn permitted, void *context);
void companion_joint_ota_nvs_close(companion_joint_ota_nvs_t *target);

#endif
