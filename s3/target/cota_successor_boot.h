#ifndef COMPANION_S3_COTA_SUCCESSOR_BOOT_H
#define COMPANION_S3_COTA_SUCCESSOR_BOOT_H

#include "cota_package.h"
#include "cota_successor_preparation.h"
#include "joint_ota_coordinator.h"
#include "s3_cota_candidate_boot_journal.h"

typedef struct {
    companion_joint_ota_record_t seed;
    uint32_t package_bytes;
    uint8_t package_sha256[32];
} companion_s3_successor_boot_hint_t;

static inline uint32_t companion_s3_successor_boot_le32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8U | (uint32_t)p[2] << 16U | (uint32_t)p[3] << 24U;
}

/* An address for reopening the package, not trusted source/target facts. */
static inline bool
companion_s3_successor_boot_hint(const uint8_t raw[COMPANION_COTA_SUCCESSOR_PREPARE_RECORD_BYTES],
                                 companion_cota_successor_hash_fn hash,
                                 companion_s3_successor_boot_hint_t *hint) {
    const uint8_t *body = raw + COMPANION_COTA_SUCCESSOR_PREPARE_BODY_OFFSET;
    const size_t boundary = COMPANION_COTA_SUCCESSOR_PREPARE_DIGEST_OFFSET;
    uint8_t digest[32];
    companion_s3_successor_boot_hint_t parsed = {
        .seed = {.transaction_id = companion_s3_successor_boot_le32(body + 4U),
                 .stage = COMPANION_JOINT_OTA_VERIFIED},
        .package_bytes = companion_s3_successor_boot_le32(body + 8U),
    };
    if (memcmp(raw, "CPR1", 4U) != 0 || memcmp(body, "CJD1", 4U) != 0 ||
        parsed.seed.transaction_id == 0U || parsed.package_bytes <= 8192U ||
        parsed.package_bytes > COMPANION_COTA_MAX_PACKAGE_BYTES ||
        !companion_cota_successor_nonzero(body + 12U, 32U) ||
        !companion_cota_successor_nonzero(body + 44U, 32U) || !hash(raw, boundary, digest) ||
        memcmp(digest, raw + boundary, sizeof(digest)) != 0) {
        return false;
    }
    memcpy(parsed.package_sha256, body + 12U, 32U);
    memcpy(parsed.seed.manifest_sha256, body + 44U, 32U);
    *hint = parsed;
    return true;
}

/* Call only with the manifest returned by complete signed V2 verification. */
static inline bool companion_s3_successor_boot_preparation_matches(
    const uint8_t raw[COMPANION_COTA_SUCCESSOR_PREPARE_RECORD_BYTES],
    const companion_s3_successor_boot_hint_t *hint, const companion_cota_successor_anchor_t *anchor,
    const companion_cota_manifest_t *manifest, companion_cota_successor_hash_fn hash) {
    uint8_t canonical[COMPANION_COTA_SUCCESSOR_PREPARE_RECORD_BYTES];
    const companion_cota_image_t *u5 = &manifest->images[0], *s3 = &manifest->images[1];
    return anchor->transaction == hint->seed.transaction_id &&
           memcmp(manifest->manifest_sha256, hint->seed.manifest_sha256, 32U) == 0 &&
           companion_cota_successor_preparation_encode(
               anchor, manifest->release_id, hint->package_bytes, hint->package_sha256,
               manifest->manifest_sha256, u5->sha256, s3->sha256, u5->bytes, s3->bytes,
               u5->security_counter, s3->security_counter, hash, canonical) &&
           memcmp(raw, canonical, sizeof(canonical)) == 0;
}

typedef enum {
    COMPANION_S3_SUCCESSOR_OTA_UNARMED,
    COMPANION_S3_SUCCESSOR_OTA_NEW,
    COMPANION_S3_SUCCESSOR_OTA_PENDING,
    COMPANION_S3_SUCCESSOR_OTA_FAILED,
    COMPANION_S3_SUCCESSOR_OTA_UNKNOWN,
} companion_s3_successor_ota_state_t;

typedef enum {
    COMPANION_S3_SUCCESSOR_BOOT_REFUSED,
    COMPANION_S3_SUCCESSOR_BOOT_SOURCE_UNSELECTED,
    COMPANION_S3_SUCCESSOR_BOOT_SOURCE_SELECTED,
    COMPANION_S3_SUCCESSOR_BOOT_PENDING,
    COMPANION_S3_SUCCESSOR_BOOT_REVERTED,
} companion_s3_successor_boot_state_t;

#define COMPANION_S3_SUCCESSOR_BOOT_SCAN_ATTEMPTS 3U
#define COMPANION_S3_SUCCESSOR_BOOT_RETRY_MS 1000U

static inline bool companion_s3_successor_boot_scan_due(unsigned attempts, uint32_t retry_at_ms,
                                                        uint32_t now_ms) {
    return attempts < COMPANION_S3_SUCCESSOR_BOOT_SCAN_ATTEMPTS &&
           (attempts == 0U || (int32_t)(now_ms - retry_at_ms) >= 0);
}

/* Both partitions have already matched the verified native identities; the
 * source has valid OTA metadata and running/selected are among these slots. */
static inline companion_s3_successor_boot_state_t companion_s3_successor_boot_classify(
    const companion_joint_ota_record_t *trial, const companion_s3_successor_boot_hint_t *hint,
    const uint8_t candidate_sha256[32], const companion_s3_cota_candidate_boot_snapshot_t *measured,
    bool candidate_running, bool candidate_selected, companion_s3_successor_ota_state_t ota,
    uint8_t *measured_boots) {
    const uint32_t tx = hint->seed.transaction_id;
    uint8_t boots = 0U;
    const bool rollback = trial->stage == COMPANION_JOINT_OTA_ROLLBACK;
    const bool paired =
        trial->stage == COMPANION_JOINT_OTA_HEALTH || trial->stage == COMPANION_JOINT_OTA_CONFIRM;
    if ((!rollback && !paired && trial->stage != COMPANION_JOINT_OTA_S3_TRIAL) ||
        trial->transaction_id != tx ||
        memcmp(trial->manifest_sha256, hint->seed.manifest_sha256, 32U) != 0) {
        return COMPANION_S3_SUCCESSOR_BOOT_REFUSED;
    }
    if (measured->present) {
        const companion_s3_cota_candidate_boot_identity_t *id = &measured->record.identity;
        if (id->transaction_id > tx ||
            (id->transaction_id == tx &&
             (memcmp(id->package_sha256, hint->package_sha256, 32U) != 0 ||
              memcmp(id->image_sha256, candidate_sha256, 32U) != 0))) {
            return COMPANION_S3_SUCCESSOR_BOOT_REFUSED;
        }
        if (id->transaction_id == tx) {
            boots = measured->record.attempts;
        }
    }
    if (boots < trial->s3_boots || boots > trial->s3_boots + (paired ? 0U : 1U)) {
        return COMPANION_S3_SUCCESSOR_BOOT_REFUSED;
    }
    if (rollback && (candidate_running || candidate_selected || boots != trial->s3_boots)) {
        return COMPANION_S3_SUCCESSOR_BOOT_REFUSED;
    }
    if (candidate_running) {
        if (!candidate_selected || ota != COMPANION_S3_SUCCESSOR_OTA_PENDING) {
            return COMPANION_S3_SUCCESSOR_BOOT_REFUSED;
        }
        if (measured_boots != NULL) {
            *measured_boots = boots;
        }
        return COMPANION_S3_SUCCESSOR_BOOT_PENDING;
    }
    if (candidate_selected) {
        return boots == 0U && ota == COMPANION_S3_SUCCESSOR_OTA_NEW
                   ? COMPANION_S3_SUCCESSOR_BOOT_SOURCE_SELECTED
                   : COMPANION_S3_SUCCESSOR_BOOT_REFUSED;
    }
    if (ota == COMPANION_S3_SUCCESSOR_OTA_FAILED) {
        if (measured_boots != NULL) {
            *measured_boots = boots;
        }
        /* Old slot metadata cannot prove a candidate boot. Both running and
         * selected are the source, so it is still safe to abort the trial. */
        return boots != 0U ? COMPANION_S3_SUCCESSOR_BOOT_REVERTED
                           : COMPANION_S3_SUCCESSOR_BOOT_SOURCE_UNSELECTED;
    }
    if (boots == 0U && ota == COMPANION_S3_SUCCESSOR_OTA_UNARMED) {
        if (measured_boots != NULL) {
            *measured_boots = 0U;
        }
        return COMPANION_S3_SUCCESSOR_BOOT_SOURCE_UNSELECTED;
    }
    return COMPANION_S3_SUCCESSOR_BOOT_REFUSED;
}

static inline bool companion_s3_successor_boot_event(const companion_joint_ota_t *owner,
                                                     uint8_t measured_boots,
                                                     companion_joint_ota_event_t *event) {
    if (!owner->initialized || owner->faulted ||
        owner->record.stage != COMPANION_JOINT_OTA_S3_TRIAL ||
        owner->record.sequence == UINT32_MAX || measured_boots > COMPANION_JOINT_OTA_MAX_BOOTS ||
        measured_boots != owner->record.s3_boots + 1U) {
        return false;
    }
    *event = (companion_joint_ota_event_t){
        .transaction_id = owner->record.transaction_id,
        .sequence = owner->record.sequence + 1U,
        .kind = COMPANION_JOINT_OTA_S3_BOOT,
    };
    return true;
}

static inline bool
companion_s3_successor_boot_source_settled(companion_s3_successor_boot_state_t state) {
    return state == COMPANION_S3_SUCCESSOR_BOOT_SOURCE_UNSELECTED ||
           state == COMPANION_S3_SUCCESSOR_BOOT_REVERTED;
}

#endif
