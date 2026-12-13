#ifndef COMPANION_U5_COTA_TRUST_POLICY_H
#define COMPANION_U5_COTA_TRUST_POLICY_H

#include "u5_cota_package.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_U5_COTA_TRUST_ENVIRONMENT_BYTES 12U
#define COMPANION_U5_COTA_TRUST_SLOT_COUNT 2U
#define COMPANION_U5_COTA_TRUST_SNAPSHOT_MAX_BYTES 512U
#define COMPANION_U5_COTA_TRUST_RECORD_HEADER_BYTES 16U
#define COMPANION_U5_COTA_TRUST_RECORD_CRC_BYTES 4U
#define COMPANION_U5_COTA_TRUST_RECORD_BYTES 544U
#define COMPANION_U5_COTA_TRUST_REAFFIRM_MAX_BYTES 1024U

typedef struct {
    char environment[COMPANION_U5_COTA_TRUST_ENVIRONMENT_BYTES];
    uint32_t epoch;
    companion_u5_cota_key_t keys[COMPANION_U5_COTA_TRUST_SLOT_COUNT];
} companion_u5_cota_trust_snapshot_t;

typedef struct {
    uint32_t generation;
    uint8_t slot;
    bool initialized;
    companion_u5_cota_trust_snapshot_t snapshot;
} companion_u5_cota_trust_state_t;

typedef struct {
    void *context;
    bool (*read)(void *context, uint8_t slot, uint8_t *record, size_t size);
    bool (*erase)(void *context, uint8_t slot);
    bool (*program)(void *context, uint8_t slot, const uint8_t *record, size_t size);
} companion_u5_cota_trust_storage_t;

/* Validate a decoded policy snapshot without changing it. */
bool companion_u5_cota_trust_snapshot_validate(const companion_u5_cota_trust_snapshot_t *snapshot);

/* Encode/decode the exact canonical COTA-TRUST-V1 snapshot bytes. */
bool companion_u5_cota_trust_snapshot_encode(const companion_u5_cota_trust_snapshot_t *snapshot,
                                             uint8_t *output, size_t capacity, size_t *length);
bool companion_u5_cota_trust_snapshot_decode(const uint8_t *encoded, size_t length,
                                             companion_u5_cota_trust_snapshot_t *snapshot);
bool companion_u5_cota_trust_snapshot_hash(const companion_u5_cota_trust_snapshot_t *snapshot,
                                           uint8_t digest[COMPANION_U5_COTA_HASH_BYTES]);

/* Fixed-size redundant records used by the target persistence adapter. */
bool companion_u5_cota_trust_record_encode(const companion_u5_cota_trust_snapshot_t *snapshot,
                                           uint32_t generation, uint8_t *record, size_t size);
bool companion_u5_cota_trust_record_decode(const uint8_t *record, size_t size,
                                           companion_u5_cota_trust_snapshot_t *snapshot,
                                           uint32_t *generation);
bool companion_u5_cota_trust_select(const uint8_t *slot0, const uint8_t *slot1,
                                    companion_u5_cota_trust_state_t *selected);
bool companion_u5_cota_trust_load(const companion_u5_cota_trust_storage_t *storage,
                                  companion_u5_cota_trust_state_t *selected);

/* Provisioning is deliberately explicit and only accepts two erased slots. */
bool companion_u5_cota_trust_provision(const companion_u5_cota_trust_storage_t *storage,
                                       const companion_u5_cota_trust_snapshot_t *snapshot,
                                       companion_u5_cota_trust_state_t *selected);

/* Commit one structurally valid, already signature-verified successor. The
 * caller must authenticate the signed rotation capsule before this function.
 * The predecessor hash and exact one-slot transition are checked here. */
bool companion_u5_cota_trust_commit_successor(
    const companion_u5_cota_trust_storage_t *storage,
    const companion_u5_cota_trust_snapshot_t *successor,
    const uint8_t predecessor_hash[COMPANION_U5_COTA_HASH_BYTES],
    companion_u5_cota_trust_state_t *selected);

/* Verify and commit only the signed exact-predecessor same-key reaffirm action. */
bool companion_u5_cota_trust_verify_reaffirm(const uint8_t *capsule, size_t capsule_bytes,
                                             const companion_u5_cota_trust_snapshot_t *current,
                                             companion_u5_cota_trust_snapshot_t *successor,
                                             bool *already_applied);
bool companion_u5_cota_trust_commit_reaffirm(const companion_u5_cota_trust_storage_t *storage,
                                             const uint8_t *capsule, size_t capsule_bytes,
                                             companion_u5_cota_trust_state_t *selected,
                                             bool *already_applied);

/* Normal package admission is strict; MCUboot's >= trial rule remains in its
 * separate security-counter adapter. */
bool companion_u5_cota_trust_counter_admits(uint32_t floor, uint32_t candidate);

#endif
