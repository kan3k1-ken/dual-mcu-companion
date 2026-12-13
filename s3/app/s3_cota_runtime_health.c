#include "s3_cota_runtime_health.h"

#include <string.h>

static uint32_t get32(const uint8_t *wire) {
    return (uint32_t)wire[0] | (uint32_t)wire[1] << 8U | (uint32_t)wire[2] << 16U |
           (uint32_t)wire[3] << 24U;
}

static void put32(uint8_t *wire, uint32_t value) {
    for (size_t i = 0U; i < 4U; ++i) {
        wire[i] = (uint8_t)(value >> (i * 8U));
    }
}

static uint32_t crc32(const uint8_t *wire, size_t bytes) {
    uint32_t crc = UINT32_MAX;
    for (size_t i = 0U; i < bytes; ++i) {
        crc ^= wire[i];
        for (unsigned bit = 0U; bit < 8U; ++bit) {
            crc = (crc & 1U) != 0U ? (crc >> 1U) ^ UINT32_C(0xedb88320) : crc >> 1U;
        }
    }
    return ~crc;
}

static bool nonzero(const uint8_t *wire, size_t bytes) {
    uint8_t value = 0U;
    for (size_t i = 0U; i < bytes; ++i) {
        value |= wire[i];
    }
    return value != 0U;
}

static bool identity_valid(const companion_s3_cota_health_identity_t *identity) {
    return identity != NULL && identity->transaction != 0U &&
           nonzero(identity->source_sha256, 32U) && nonzero(identity->package_sha256, 32U) &&
           nonzero(identity->manifest_sha256, 32U);
}

static bool identity_equal(const companion_s3_cota_health_identity_t *a,
                           const companion_s3_cota_health_identity_t *b) {
    return a->transaction == b->transaction &&
           memcmp(a->source_sha256, b->source_sha256, 32U) == 0 &&
           memcmp(a->package_sha256, b->package_sha256, 32U) == 0 &&
           memcmp(a->manifest_sha256, b->manifest_sha256, 32U) == 0;
}

static bool mask_valid(uint32_t mask) {
    return (mask & COMPANION_S3_COTA_LOCAL_HEALTH_REQUIRED) ==
               COMPANION_S3_COTA_LOCAL_HEALTH_REQUIRED &&
           (mask & ~(uint32_t)COMPANION_S3_COTA_LOCAL_HEALTH_ALL) == 0U;
}

bool companion_s3_cota_health_baseline_encode(const companion_s3_cota_health_baseline_t *baseline,
                                              uint8_t wire[COMPANION_S3_COTA_HEALTH_RECORD_BYTES]) {
    if (baseline == NULL || wire == NULL || !baseline->present || baseline->generation == 0U ||
        !identity_valid(&baseline->identity) || !mask_valid(baseline->required_mask)) {
        return false;
    }
    memset(wire, 0, COMPANION_S3_COTA_HEALTH_RECORD_BYTES);
    memcpy(wire, "SHB1", 4U);
    wire[4] = 1U;
    put32(wire + 8U, baseline->generation);
    put32(wire + 12U, baseline->identity.transaction);
    put32(wire + 16U, baseline->required_mask);
    memcpy(wire + 20U, baseline->identity.source_sha256, 32U);
    memcpy(wire + 52U, baseline->identity.package_sha256, 32U);
    memcpy(wire + 84U, baseline->identity.manifest_sha256, 32U);
    put32(wire + 116U, crc32(wire, 116U));
    return true;
}

bool companion_s3_cota_health_baseline_decode(
    const uint8_t wire[COMPANION_S3_COTA_HEALTH_RECORD_BYTES],
    companion_s3_cota_health_baseline_t *baseline) {
    companion_s3_cota_health_baseline_t decoded = {.present = true};
    if (wire == NULL || baseline == NULL || memcmp(wire, "SHB1", 4U) != 0 || wire[4] != 1U ||
        wire[5] != 0U || wire[6] != 0U || wire[7] != 0U ||
        get32(wire + 116U) != crc32(wire, 116U)) {
        return false;
    }
    decoded.generation = get32(wire + 8U);
    decoded.identity.transaction = get32(wire + 12U);
    decoded.required_mask = get32(wire + 16U);
    memcpy(decoded.identity.source_sha256, wire + 20U, 32U);
    memcpy(decoded.identity.package_sha256, wire + 52U, 32U);
    memcpy(decoded.identity.manifest_sha256, wire + 84U, 32U);
    if (decoded.generation == 0U || !identity_valid(&decoded.identity) ||
        !mask_valid(decoded.required_mask)) {
        return false;
    }
    *baseline = decoded;
    return true;
}

static bool erased(const uint8_t wire[COMPANION_S3_COTA_HEALTH_RECORD_BYTES]) {
    for (size_t i = 0U; i < COMPANION_S3_COTA_HEALTH_RECORD_BYTES; ++i) {
        if (wire[i] != UINT8_MAX) {
            return false;
        }
    }
    return true;
}

static bool load(const companion_s3_cota_health_backend_t *backend,
                 companion_s3_cota_health_baseline_t *baseline) {
    uint8_t wire[2][COMPANION_S3_COTA_HEALTH_RECORD_BYTES];
    companion_s3_cota_health_baseline_t slots[2] = {0};
    bool valid[2];
    for (uint8_t slot = 0U; slot < 2U; ++slot) {
        if (!backend->read(backend->context, slot, wire[slot], sizeof(wire[slot]))) {
            return false;
        }
        valid[slot] = companion_s3_cota_health_baseline_decode(wire[slot], &slots[slot]);
        if (!valid[slot] && !erased(wire[slot])) {
            return false;
        }
    }
    if (!valid[0] && !valid[1]) {
        *baseline = (companion_s3_cota_health_baseline_t){0};
        return true;
    }
    uint8_t selected = valid[1] ? 1U : 0U;
    if (valid[0] && valid[1]) {
        selected = slots[0].generation > slots[1].generation ? 0U : 1U;
        const companion_s3_cota_health_baseline_t *older = &slots[1U - selected];
        const companion_s3_cota_health_baseline_t *newer = &slots[selected];
        if (older->generation == UINT32_MAX || newer->generation != older->generation + 1U ||
            newer->identity.transaction <= older->identity.transaction) {
            return false;
        }
    } else if (slots[selected].generation != 1U) {
        return false;
    }
    slots[selected].slot = selected;
    *baseline = slots[selected];
    return true;
}

bool companion_s3_cota_runtime_health_init(companion_s3_cota_runtime_health_t *owner,
                                           const companion_s3_cota_health_backend_t *backend) {
    if (owner == NULL || owner->initialized || backend == NULL || backend->read == NULL ||
        backend->write == NULL || backend->sync == NULL) {
        return false;
    }
    companion_s3_cota_runtime_health_t initialized = {.backend = *backend, .initialized = true};
    if (!load(backend, &initialized.baseline)) {
        return false;
    }
    *owner = initialized;
    return true;
}

bool companion_s3_cota_runtime_health_observe(companion_s3_cota_runtime_health_t *owner,
                                              uint32_t available_mask, uint32_t healthy_mask,
                                              uint32_t now_ms) {
    if (owner == NULL || !owner->initialized || owner->faulted) {
        return false;
    }
    owner->observed = false;
    owner->healthy_mask = 0U;
    if (!mask_valid(available_mask) || (healthy_mask & ~available_mask) != 0U) {
        return false;
    }
    owner->available_mask = available_mask;
    owner->healthy_mask = healthy_mask;
    owner->observed_ms = now_ms;
    owner->observed = true;
    return true;
}

static bool observed_fresh(const companion_s3_cota_runtime_health_t *owner, uint32_t now_ms) {
    return owner->observed &&
           (uint32_t)(now_ms - owner->observed_ms) <= COMPANION_S3_COTA_LOCAL_HEALTH_FRESH_MS;
}

uint32_t companion_s3_cota_ota_required_mask(uint32_t mask) {
    return mask & ~(uint32_t)COMPANION_S3_COTA_LOCAL_HEALTH_MEDIA;
}

bool companion_s3_cota_runtime_health_bind_source(
    companion_s3_cota_runtime_health_t *owner, const companion_s3_cota_health_identity_t *identity,
    bool exact_source_verified, uint32_t now_ms) {
    if (owner == NULL || !owner->initialized || owner->faulted || !identity_valid(identity) ||
        !exact_source_verified || !observed_fresh(owner, now_ms)) {
        return false;
    }
    const uint32_t required = companion_s3_cota_ota_required_mask(owner->available_mask);
    if ((owner->healthy_mask & required) != required) {
        return false;
    }
    companion_s3_cota_health_baseline_t current;
    if (!load(&owner->backend, &current)) {
        owner->faulted = true;
        return false;
    }
    if (current.present && current.identity.transaction == identity->transaction) {
        if (!identity_equal(&current.identity, identity) ||
            companion_s3_cota_ota_required_mask(current.required_mask) != required) {
            return false;
        }
        owner->baseline = current;
        return true;
    }
    if (current.present && (current.identity.transaction >= identity->transaction ||
                            current.generation == UINT32_MAX)) {
        return false;
    }
    companion_s3_cota_health_baseline_t next = {
        .identity = *identity,
        .required_mask = required,
        .generation = current.present ? current.generation + 1U : 1U,
        .slot = current.present ? (uint8_t)(1U - current.slot) : 0U,
        .present = true,
    };
    uint8_t wire[COMPANION_S3_COTA_HEALTH_RECORD_BYTES];
    uint8_t readback[COMPANION_S3_COTA_HEALTH_RECORD_BYTES];
    if (!companion_s3_cota_health_baseline_encode(&next, wire) ||
        !owner->backend.write(owner->backend.context, next.slot, wire, sizeof(wire)) ||
        !owner->backend.sync(owner->backend.context, next.slot) ||
        !owner->backend.read(owner->backend.context, next.slot, readback, sizeof(readback)) ||
        memcmp(wire, readback, sizeof(wire)) != 0 || !load(&owner->backend, &current) ||
        current.generation != next.generation || current.required_mask != next.required_mask ||
        !identity_equal(&current.identity, identity)) {
        owner->faulted = true;
        owner->healthy_mask = 0U;
        return false;
    }
    owner->baseline = current;
    return true;
}

bool companion_s3_cota_runtime_health_bound(const companion_s3_cota_runtime_health_t *owner,
                                            const companion_s3_cota_health_identity_t *identity) {
    return owner != NULL && owner->initialized && !owner->faulted && identity_valid(identity) &&
           owner->baseline.present && identity_equal(&owner->baseline.identity, identity);
}

bool companion_s3_cota_runtime_health_healthy(const companion_s3_cota_runtime_health_t *owner,
                                              const companion_s3_cota_health_identity_t *identity,
                                              uint32_t now_ms) {
    if (!companion_s3_cota_runtime_health_bound(owner, identity) ||
        !observed_fresh(owner, now_ms)) {
        return false;
    }
    const uint32_t required = companion_s3_cota_ota_required_mask(owner->baseline.required_mask);
    return (owner->healthy_mask & required) == required;
}
