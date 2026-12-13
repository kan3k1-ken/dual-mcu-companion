#ifndef COMPANION_S3_JOINT_OTA_JOURNAL_H
#define COMPANION_S3_JOINT_OTA_JOURNAL_H

#include "joint_ota_coordinator.h"
#include <stddef.h>

#define COMPANION_JOINT_OTA_JOURNAL_BYTES 64U

typedef struct {
    companion_joint_ota_record_t record;
    uint32_t generation;
    uint8_t slot;
    bool present;
} companion_joint_ota_journal_snapshot_t;

/* A failed slot write must preserve the other committed slot, using separate
 * erase pages or a transactional store such as NVS. write replaces only the
 * indicated slot; sync makes that write durable. Reads
 * return exactly 64 bytes; a never-written slot reads all 0xff. No raw addresses
 * or Flash operations exist in this module. CRC detects damage, not tampering. */
typedef struct {
    void *context;
    bool (*read)(void *context, uint8_t slot, uint8_t *bytes, size_t length);
    bool (*write)(void *context, uint8_t slot, const uint8_t *bytes, size_t length);
    bool (*sync)(void *context, uint8_t slot);
} companion_joint_ota_journal_backend_t;

typedef struct {
    companion_joint_ota_journal_backend_t backend;
    bool initialized;
    bool faulted;
} companion_joint_ota_journal_t;

bool companion_joint_ota_journal_encode(const companion_joint_ota_record_t *record,
                                        uint32_t generation, uint8_t *bytes, size_t length);
bool companion_joint_ota_journal_decode(const uint8_t *bytes, size_t length,
                                        companion_joint_ota_record_t *record, uint32_t *generation);
bool companion_joint_ota_journal_load(const companion_joint_ota_journal_backend_t *backend,
                                      companion_joint_ota_journal_snapshot_t *snapshot);
bool companion_joint_ota_journal_init(companion_joint_ota_journal_t *journal,
                                      const companion_joint_ota_journal_backend_t *backend);
/* Directly bindable to companion_joint_ota_save_fn; failure latches until a new
 * owner explicitly reloads/reconciles the journal after restart or maintenance. */
bool companion_joint_ota_journal_save(void *context, const companion_joint_ota_record_t *record);

#endif
