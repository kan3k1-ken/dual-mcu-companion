#ifndef COMPANION_COTA_SUCCESSOR_BINDING_H
#define COMPANION_COTA_SUCCESSOR_BINDING_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define COMPANION_COTA_SUCCESSOR_PREFIX "succ1-"
#define COMPANION_COTA_SUCCESSOR_ID_BYTES 50U
#define COMPANION_COTA_SUCCESSOR_MANIFEST_VERSION 2U
/* SNAPSHOT request and response prefix for a measured, non-running fallback. */
#define COMPANION_COTA_SUCCESSOR_PREDECESSOR_MARKER "CSP1"
#define COMPANION_COTA_SUCCESSOR_PREDECESSOR_MARKER_BYTES 4U

/* Authenticated SNAPSHOT extensions, all integers little-endian. CSO1 carries
 * predecessor transaction, package bytes/hash, and a 288-byte S3 source
 * snapshot. CSQ1 carries the package hash. CSR1 carries state, checked bytes
 * and the manifest hash (zero except on VERIFIED). */
#define COMPANION_COTA_SUCCESSOR_OFFER "CSO1"
#define COMPANION_COTA_SUCCESSOR_QUERY "CSQ1"
#define COMPANION_COTA_SUCCESSOR_RESULT "CSR1"
#define COMPANION_COTA_SUCCESSOR_OFFER_PREFIX 44U
#define COMPANION_COTA_SUCCESSOR_QUERY_BYTES 36U
#define COMPANION_COTA_SUCCESSOR_RESULT_BYTES 44U
#define COMPANION_COTA_SUCCESSOR_CHECKING 1U
#define COMPANION_COTA_SUCCESSOR_VERIFIED 2U
#define COMPANION_COTA_SUCCESSOR_REJECTED 3U

typedef struct companion_cota_successor_anchor {
    uint32_t predecessor_transaction, transaction, trust_epoch, pair_generation;
    uint32_t rollback_floor[2];
    uint8_t u5_uid[12], s3_mac[6], pair_key_id[8];
    uint8_t trust_sha256[32], predecessor_package_sha256[32], predecessor_decision_sha256[32];
    uint8_t source_sha256[2][32];
} companion_cota_successor_anchor_t;

typedef bool (*companion_cota_successor_hash_fn)(const uint8_t *, size_t, uint8_t[32]);

static inline bool companion_cota_successor_nonzero(const uint8_t *bytes, size_t length) {
    uint8_t any = 0U;
    for (size_t i = 0; i < length; ++i) {
        any |= bytes[i];
    }
    return any != 0U;
}

/* The caller must prove both confirmed source counters equal these protected
 * floors. This primitive does not read state or authorize any transition. */
static inline bool companion_cota_successor_id(const companion_cota_successor_anchor_t *anchor,
                                               const uint8_t u5_target[32],
                                               const uint8_t s3_target[32],
                                               companion_cota_successor_hash_fn hash,
                                               char id[COMPANION_COTA_SUCCESSOR_ID_BYTES]) {
    static const uint8_t domain[] = "COTA-TERMINAL-SUCCESSOR-V1";
    static const char alphabet[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    uint8_t input[sizeof(domain) + 6U * 4U + 12U + 6U + 8U + 7U * 32U];
    uint8_t digest[32];
    if (anchor == NULL || u5_target == NULL || s3_target == NULL || hash == NULL || id == NULL ||
        anchor->predecessor_transaction == 0U ||
        anchor->transaction <= anchor->predecessor_transaction || anchor->trust_epoch == 0U ||
        anchor->pair_generation == 0U || anchor->rollback_floor[0] == 0U ||
        anchor->rollback_floor[1] == 0U ||
        !companion_cota_successor_nonzero(anchor->u5_uid, sizeof(anchor->u5_uid)) ||
        !companion_cota_successor_nonzero(anchor->s3_mac, sizeof(anchor->s3_mac)) ||
        !companion_cota_successor_nonzero(anchor->pair_key_id, sizeof(anchor->pair_key_id)) ||
        !companion_cota_successor_nonzero(anchor->trust_sha256, 32U) ||
        !companion_cota_successor_nonzero(anchor->predecessor_package_sha256, 32U) ||
        !companion_cota_successor_nonzero(anchor->predecessor_decision_sha256, 32U) ||
        !companion_cota_successor_nonzero(anchor->source_sha256[0], 32U) ||
        !companion_cota_successor_nonzero(anchor->source_sha256[1], 32U) ||
        !companion_cota_successor_nonzero(u5_target, 32U) ||
        !companion_cota_successor_nonzero(s3_target, 32U)) {
        return false;
    }
    const uint32_t scalars[] = {
        anchor->predecessor_transaction, anchor->transaction,       anchor->trust_epoch,
        anchor->pair_generation,         anchor->rollback_floor[0], anchor->rollback_floor[1]};
    memcpy(input, domain, sizeof(domain));
    size_t at = sizeof(domain);
    for (size_t i = 0; i < sizeof(scalars) / sizeof(scalars[0]); ++i) {
        for (unsigned j = 0; j < 4U; ++j) {
            input[at++] = (uint8_t)(scalars[i] >> (8U * j));
        }
    }
    const uint8_t *fields[] = {anchor->u5_uid,
                               anchor->s3_mac,
                               anchor->pair_key_id,
                               anchor->trust_sha256,
                               anchor->predecessor_package_sha256,
                               anchor->predecessor_decision_sha256,
                               anchor->source_sha256[0],
                               anchor->source_sha256[1],
                               u5_target,
                               s3_target};
    const size_t lengths[] = {12U, 6U, 8U, 32U, 32U, 32U, 32U, 32U, 32U, 32U};
    for (size_t i = 0; i < sizeof(lengths) / sizeof(lengths[0]); ++i) {
        memcpy(input + at, fields[i], lengths[i]);
        at += lengths[i];
    }
    if (!hash(input, at, digest)) {
        return false;
    }
    at = sizeof(COMPANION_COTA_SUCCESSOR_PREFIX) - 1U;
    memcpy(id, COMPANION_COTA_SUCCESSOR_PREFIX, at);
    for (size_t i = 0; i < 30U; i += 3U) {
        id[at++] = alphabet[digest[i] >> 2U];
        id[at++] = alphabet[((digest[i] & 3U) << 4U) | (digest[i + 1U] >> 4U)];
        id[at++] = alphabet[((digest[i + 1U] & 15U) << 2U) | (digest[i + 2U] >> 6U)];
        id[at++] = alphabet[digest[i + 2U] & 63U];
    }
    id[at++] = alphabet[digest[30] >> 2U];
    id[at++] = alphabet[((digest[30] & 3U) << 4U) | (digest[31] >> 4U)];
    id[at++] = alphabet[(digest[31] & 15U) << 2U];
    id[at] = '\0';
    return true;
}

/* Ordinary policies cannot consume a successor. A successor policy requires
 * the signed manifest's target hashes and the same floors as the live anchor. */
static inline bool companion_cota_successor_release_allowed(
    const char *release, const companion_cota_successor_anchor_t *anchor,
    const uint32_t rollback_floor[2], const uint8_t u5_target[32], const uint8_t s3_target[32],
    companion_cota_successor_hash_fn hash) {
    const size_t prefix_bytes = sizeof(COMPANION_COTA_SUCCESSOR_PREFIX) - 1U;
    const bool reserved = strncmp(release, COMPANION_COTA_SUCCESSOR_PREFIX, prefix_bytes) == 0;
    char expected[COMPANION_COTA_SUCCESSOR_ID_BYTES];
    if (anchor == NULL) {
        return !reserved;
    }
    return reserved && anchor->rollback_floor[0] == rollback_floor[0] &&
           anchor->rollback_floor[1] == rollback_floor[1] &&
           companion_cota_successor_id(anchor, u5_target, s3_target, hash, expected) &&
           strcmp(release, expected) == 0;
}

#endif
