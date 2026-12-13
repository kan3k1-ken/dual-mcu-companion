#include "s3_cota_runtime_health.h"

#include <stdio.h>
#include <string.h>

static unsigned checks, failures;
#define CHECK(value)                                                                               \
    do {                                                                                           \
        ++checks;                                                                                  \
        if (!(value)) {                                                                            \
            ++failures;                                                                            \
            fprintf(stderr, "line %d: %s\n", __LINE__, #value);                                    \
        }                                                                                          \
    } while (0)

typedef struct {
    uint8_t wire[2][COMPANION_S3_COTA_HEALTH_RECORD_BYTES];
    bool fail_read, fail_write, fail_sync, corrupt_readback;
    unsigned writes;
} storage_t;

static bool read_slot(void *context, uint8_t slot, uint8_t *wire, size_t bytes) {
    storage_t *store = context;
    if (store->fail_read || slot > 1U || bytes != sizeof(store->wire[slot])) {
        return false;
    }
    memcpy(wire, store->wire[slot], bytes);
    if (store->corrupt_readback && store->writes != 0U) {
        wire[20] ^= 1U;
    }
    return true;
}
static bool write_slot(void *context, uint8_t slot, const uint8_t *wire, size_t bytes) {
    storage_t *store = context;
    ++store->writes;
    if (store->fail_write || slot > 1U || bytes != sizeof(store->wire[slot])) {
        return false;
    }
    memcpy(store->wire[slot], wire, bytes);
    return true;
}
static bool sync_slot(void *context, uint8_t slot) {
    (void)slot;
    return !((storage_t *)context)->fail_sync;
}

static companion_s3_cota_health_backend_t backend(storage_t *store) {
    return (companion_s3_cota_health_backend_t){store, read_slot, write_slot, sync_slot};
}
static companion_s3_cota_health_identity_t identity(uint32_t transaction) {
    companion_s3_cota_health_identity_t id = {.transaction = transaction};
    memset(id.source_sha256, 0x11, 32U);
    memset(id.package_sha256, 0x22, 32U);
    memset(id.manifest_sha256, 0x33, 32U);
    return id;
}

int main(void) {
    storage_t store = {0};
    memset(store.wire, UINT8_MAX, sizeof(store.wire));
    companion_s3_cota_health_backend_t io = backend(&store);
    companion_s3_cota_runtime_health_t owner = {0}, restarted = {0};
    companion_s3_cota_health_identity_t id = identity(1U), wrong;
    const uint32_t all = COMPANION_S3_COTA_LOCAL_HEALTH_ALL;
    const uint32_t media = COMPANION_S3_COTA_LOCAL_HEALTH_MEDIA;
    CHECK(companion_s3_cota_runtime_health_init(&owner, &io));
    CHECK(!companion_s3_cota_runtime_health_healthy(&owner, &id, 1000U));
    CHECK(!companion_s3_cota_runtime_health_bind_source(&owner, &id, true, 1000U));
    CHECK(companion_s3_cota_runtime_health_observe(&owner, all, all & ~media, 1000U));
    CHECK(!companion_s3_cota_runtime_health_bind_source(&owner, &id, false, 1000U));
    CHECK(store.writes == 0U);
    CHECK(!companion_s3_cota_runtime_health_bind_source(&owner, &id, true, 3001U));
    CHECK(companion_s3_cota_runtime_health_bind_source(&owner, &id, true, 1000U));
    CHECK(store.writes == 1U);
    CHECK(owner.baseline.required_mask == (all & ~media) && owner.available_mask == all &&
          owner.healthy_mask == (all & ~media));
    CHECK(companion_s3_cota_runtime_health_bind_source(&owner, &id, true, 1000U));
    CHECK(store.writes == 1U);
    CHECK(companion_s3_cota_runtime_health_healthy(&owner, &id, 3000U));
    CHECK(!companion_s3_cota_runtime_health_healthy(&owner, &id, 3001U));
    CHECK(!companion_s3_cota_runtime_health_healthy(&owner, &id, 999U));
    /* Restore a real pre-change SHB1 encoding with camera/audio recorded as required. */
    companion_s3_cota_health_baseline_t legacy = owner.baseline;
    legacy.required_mask = all;
    CHECK(companion_s3_cota_health_baseline_encode(&legacy, store.wire[0]));
    uint8_t original[sizeof(store.wire[0])];
    memcpy(original, store.wire[0], sizeof(original));
    CHECK(companion_s3_cota_runtime_health_init(&restarted, &io));
    CHECK(companion_s3_cota_runtime_health_bound(&restarted, &id));
    CHECK(!companion_s3_cota_runtime_health_healthy(&restarted, &id, 1000U));
    for (uint32_t bit = 1U; bit <= all; bit <<= 1U) {
        const bool diagnostic = (bit & media) != 0U;
        CHECK(companion_s3_cota_runtime_health_observe(&restarted, all, all & ~bit, 1000U));
        CHECK(companion_s3_cota_runtime_health_healthy(&restarted, &id, 1000U) == diagnostic);
        CHECK(companion_s3_cota_runtime_health_bind_source(&restarted, &id, true, 1000U) ==
              diagnostic);
        if ((bit & COMPANION_S3_COTA_LOCAL_HEALTH_REQUIRED) == 0U) {
            CHECK(companion_s3_cota_runtime_health_observe(&restarted, all & ~bit, all & ~bit,
                                                           1000U));
            CHECK(companion_s3_cota_runtime_health_healthy(&restarted, &id, 1000U) == diagnostic);
            CHECK(companion_s3_cota_runtime_health_bind_source(&restarted, &id, true, 1000U) ==
                  diagnostic);
        }
    }
    CHECK(store.writes == 1U && memcmp(original, store.wire[0], sizeof(original)) == 0);
    CHECK(companion_s3_cota_runtime_health_observe(&restarted, all, all, 1000U));
    CHECK(companion_s3_cota_runtime_health_healthy(&restarted, &id, 1000U));
    CHECK(!companion_s3_cota_runtime_health_observe(&restarted, all, UINT32_MAX, 1000U));
    CHECK(!companion_s3_cota_runtime_health_healthy(&restarted, &id, 1000U));
    CHECK(companion_s3_cota_runtime_health_observe(&restarted, all, all, UINT32_MAX - 1000U));
    CHECK(companion_s3_cota_runtime_health_healthy(&restarted, &id, 500U));
    CHECK(!companion_s3_cota_runtime_health_healthy(&restarted, &id, 1100U));
    CHECK(companion_s3_cota_runtime_health_observe(&restarted, all, all, 1000U));
    for (unsigned field = 0U; field < 4U; ++field) {
        wrong = id;
        if (field == 0U) {
            ++wrong.transaction;
        }
        if (field == 1U) {
            wrong.source_sha256[0] ^= 1U;
        }
        if (field == 2U) {
            wrong.package_sha256[0] ^= 1U;
        }
        if (field == 3U) {
            wrong.manifest_sha256[0] ^= 1U;
        }
        CHECK(!companion_s3_cota_runtime_health_healthy(&restarted, &wrong, 1000U));
        if (field != 0U) {
            CHECK(!companion_s3_cota_runtime_health_bind_source(&restarted, &wrong, true, 1000U));
        }
    }
    uint8_t encoded[COMPANION_S3_COTA_HEALTH_RECORD_BYTES], corrupt[sizeof(encoded)];
    companion_s3_cota_health_baseline_t decoded;
    CHECK(companion_s3_cota_health_baseline_encode(&owner.baseline, encoded));
    CHECK(companion_s3_cota_health_baseline_decode(encoded, &decoded));
    for (size_t byte = 0U; byte < sizeof(encoded); ++byte) {
        memcpy(corrupt, encoded, sizeof(corrupt));
        corrupt[byte] ^= 1U;
        CHECK(!companion_s3_cota_health_baseline_decode(corrupt, &decoded));
    }
    id.transaction = 2U;
    CHECK(companion_s3_cota_runtime_health_bind_source(&restarted, &id, true, 1000U));
    CHECK(restarted.baseline.generation == 2U);
    wrong = id;
    --wrong.transaction;
    CHECK(!companion_s3_cota_runtime_health_bind_source(&restarted, &wrong, true, 1000U));
    for (unsigned fault = 0U; fault < 4U; ++fault) {
        storage_t broken = {0};
        memset(broken.wire, UINT8_MAX, sizeof(broken.wire));
        companion_s3_cota_health_backend_t failed_io = backend(&broken);
        companion_s3_cota_runtime_health_t failed = {0};
        CHECK(companion_s3_cota_runtime_health_init(&failed, &failed_io));
        CHECK(companion_s3_cota_runtime_health_observe(&failed, all, all, 1000U));
        broken.fail_read = fault == 0U;
        broken.fail_write = fault == 1U;
        broken.fail_sync = fault == 2U;
        broken.corrupt_readback = fault == 3U;
        CHECK(!companion_s3_cota_runtime_health_bind_source(&failed, &id, true, 1000U));
        CHECK(failed.faulted);
        CHECK(!companion_s3_cota_runtime_health_healthy(&failed, &id, 1000U));
        CHECK(!companion_s3_cota_runtime_health_bind_source(&failed, &id, true, 1000U));
    }
    printf("S3 runtime health: %u checks, %u failures; reset never restores health\n", checks,
           failures);
    return failures == 0U ? 0 : 1;
}
