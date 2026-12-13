#ifndef COMPANION_U5_COTA_SNAPSHOT_H
#define COMPANION_U5_COTA_SNAPSHOT_H

#include "u5_cota_peer_facts.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_U5_COTA_SNAPSHOT_BYTES 288U
#define COMPANION_U5_COTA_SNAPSHOT_STRING_BYTES 32U
#define COMPANION_U5_COTA_SNAPSHOT_HASH_BYTES 32U
#define COMPANION_U5_COTA_SNAPSHOT_VERSION_LEGACY 1U
#define COMPANION_U5_COTA_SNAPSHOT_VERSION 2U

enum {
    COMPANION_U5_COTA_SNAPSHOT_FLAG_VALID = 1U << 0,
    COMPANION_U5_COTA_SNAPSHOT_FLAG_CONFIRMED = 1U << 1,
    COMPANION_U5_COTA_SNAPSHOT_FLAG_TRUST_PRESENT = 1U << 2,
    COMPANION_U5_COTA_SNAPSHOT_FLAG_DECISION_PRESENT = 1U << 3,
    COMPANION_U5_COTA_SNAPSHOT_FLAG_ACTIVE = 1U << 4,
    COMPANION_U5_COTA_SNAPSHOT_FLAG_CANDIDATE_RUNNING = 1U << 5
};

typedef struct companion_u5_cota_snapshot {
    uint16_t flags;
    uint8_t boot_slot;
    uint8_t trial_attempts;
    bool candidate_running;
    uint32_t security_counter;
    uint32_t rollback_floor;
    uint32_t trust_epoch;
    uint32_t active_transaction;
    uint64_t observed_timestamp_ms;
    uint8_t image_sha256[COMPANION_U5_COTA_SNAPSHOT_HASH_BYTES];
    uint8_t trust_sha256[COMPANION_U5_COTA_SNAPSHOT_HASH_BYTES];
    uint8_t active_package_sha256[COMPANION_U5_COTA_SNAPSHOT_HASH_BYTES];
    uint8_t durable_decision_sha256[COMPANION_U5_COTA_SNAPSHOT_HASH_BYTES];
    char hardware[COMPANION_U5_COTA_SNAPSHOT_STRING_BYTES];
    char version[COMPANION_U5_COTA_SNAPSHOT_STRING_BYTES];
} companion_u5_cota_snapshot_t;

bool companion_u5_cota_snapshot_encode(const companion_u5_cota_snapshot_t *snapshot, uint8_t *wire,
                                       size_t capacity, size_t *length);
bool companion_u5_cota_snapshot_decode(const uint8_t *wire, size_t length,
                                       companion_u5_cota_snapshot_t *snapshot);
bool companion_u5_cota_snapshot_validate(const companion_u5_cota_snapshot_t *snapshot);

/* Called only after the session owner has matched the exact response envelope.
 * Remote timestamps are descriptive; local observation time owns freshness. */
bool companion_u5_cota_snapshot_publish_peer_facts(
    companion_u5_cota_peer_facts_owner_t *owner,
    const uint8_t session[COMPANION_U5_COTA_PEER_FACTS_SESSION_BYTES], uint32_t transaction,
    const uint8_t manifest_sha256[COMPANION_U5_COTA_HASH_BYTES], const uint8_t *wire, size_t length,
    uint32_t observed_at_ms);

#endif
