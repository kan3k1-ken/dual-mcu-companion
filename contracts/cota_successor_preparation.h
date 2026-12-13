#ifndef COMPANION_COTA_SUCCESSOR_PREPARATION_H
#define COMPANION_COTA_SUCCESSOR_PREPARATION_H

#include "cota_successor_binding.h"

#define COMPANION_COTA_SUCCESSOR_PREPARE "CSM1"
/* Same digest request and CSA1 reply, but cannot create or repair a record. */
#define COMPANION_COTA_SUCCESSOR_PREPARE_RECHECK "CSK1"
#define COMPANION_COTA_SUCCESSOR_PREPARED "CSA1"
#define COMPANION_COTA_SUCCESSOR_HEALTH "CSH1"
#define COMPANION_COTA_SUCCESSOR_PREPARE_WIRE_BYTES 36U
#define COMPANION_COTA_SUCCESSOR_PREPARE_BODY_OFFSET 56U
#define COMPANION_COTA_SUCCESSOR_PREPARE_DIGEST_OFFSET 336U
#define COMPANION_COTA_SUCCESSOR_PREPARE_RECORD_BYTES 368U

static inline void companion_cota_prepare_put_le32(uint8_t *out, uint32_t value) {
    for (unsigned i = 0; i < 4U; ++i) {
        out[i] = (uint8_t)(value >> (8U * i));
    }
}

/* The signed release ID binds the predecessor and pair; CJD1 and the image
 * lengths bind the exact verified package. This is not a joint decision. */
static inline bool companion_cota_successor_preparation_encode(
    const companion_cota_successor_anchor_t *anchor, const char *release, uint32_t package_bytes,
    const uint8_t package[32], const uint8_t manifest[32], const uint8_t u5_target[32],
    const uint8_t s3_target[32], uint32_t u5_bytes, uint32_t s3_bytes, uint32_t u5_counter,
    uint32_t s3_counter, companion_cota_successor_hash_fn hash,
    uint8_t record[COMPANION_COTA_SUCCESSOR_PREPARE_RECORD_BYTES]) {
    if (anchor == NULL || release == NULL || package == NULL || manifest == NULL ||
        record == NULL || package_bytes == 0U || u5_bytes == 0U || u5_bytes >= package_bytes ||
        s3_bytes == 0U || s3_bytes >= package_bytes - u5_bytes ||
        u5_counter <= anchor->rollback_floor[0] || s3_counter <= anchor->rollback_floor[1] ||
        !companion_cota_successor_nonzero(package, 32U) ||
        !companion_cota_successor_nonzero(manifest, 32U) ||
        !companion_cota_successor_release_allowed(release, anchor, anchor->rollback_floor,
                                                  u5_target, s3_target, hash)) {
        return false;
    }
    memset(record, 0, COMPANION_COTA_SUCCESSOR_PREPARE_RECORD_BYTES);
    memcpy(record, "CPR1", 4U);
    memcpy(record + 4U, release, COMPANION_COTA_SUCCESSOR_ID_BYTES);
    uint8_t *body = record + COMPANION_COTA_SUCCESSOR_PREPARE_BODY_OFFSET;
    memcpy(body, "CJD1", 4U);
    companion_cota_prepare_put_le32(body + 4U, anchor->transaction);
    companion_cota_prepare_put_le32(body + 8U, package_bytes);
    memcpy(body + 12U, package, 32U);
    memcpy(body + 44U, manifest, 32U);
    companion_cota_prepare_put_le32(body + 76U, anchor->trust_epoch);
    memcpy(body + 80U, anchor->trust_sha256, 32U);
    memcpy(body + 112U, anchor->source_sha256[0], 32U);
    memcpy(body + 144U, anchor->source_sha256[1], 32U);
    memcpy(body + 176U, u5_target, 32U);
    memcpy(body + 208U, s3_target, 32U);
    companion_cota_prepare_put_le32(body + 240U, anchor->rollback_floor[0]);
    companion_cota_prepare_put_le32(body + 244U, anchor->rollback_floor[1]);
    companion_cota_prepare_put_le32(body + 248U, anchor->rollback_floor[0]);
    companion_cota_prepare_put_le32(body + 252U, anchor->rollback_floor[1]);
    companion_cota_prepare_put_le32(body + 256U, u5_counter);
    companion_cota_prepare_put_le32(body + 260U, s3_counter);
    companion_cota_prepare_put_le32(body + 264U, u5_bytes);
    companion_cota_prepare_put_le32(body + 268U, s3_bytes);
    return hash(record, COMPANION_COTA_SUCCESSOR_PREPARE_DIGEST_OFFSET,
                record + COMPANION_COTA_SUCCESSOR_PREPARE_DIGEST_OFFSET);
}

typedef bool (*companion_cota_prepare_read_fn)(void *, uint8_t *, size_t);
typedef bool (*companion_cota_prepare_write_fn)(void *, const uint8_t *, size_t);

/* Only an exact replay or an interrupted write of compatible bytes is
 * allowed. A valid preparation with a different binding is never replaced. */
static inline bool companion_cota_successor_preparation_ensure(
    const uint8_t record[COMPANION_COTA_SUCCESSOR_PREPARE_RECORD_BYTES],
    companion_cota_successor_hash_fn hash, companion_cota_prepare_read_fn read,
    companion_cota_prepare_write_fn write, void *context) {
    _Alignas(16) uint8_t current[COMPANION_COTA_SUCCESSOR_PREPARE_RECORD_BYTES];
    uint8_t digest[32];
    const size_t boundary = COMPANION_COTA_SUCCESSOR_PREPARE_DIGEST_OFFSET;
    if (!read(context, current, sizeof(current))) {
        return false;
    }
    if (memcmp(current, record, sizeof(current)) == 0) {
        return true;
    }
    if (write == NULL || !hash(current, boundary, digest) ||
        memcmp(current + boundary, digest, sizeof(digest)) == 0) {
        return false;
    }
    for (size_t i = 0U; i < sizeof(current); ++i) {
        if ((current[i] & record[i]) != record[i]) {
            return false;
        }
    }
    return write(context, record, sizeof(current)) && read(context, current, sizeof(current)) &&
           memcmp(current, record, sizeof(current)) == 0;
}

#endif
