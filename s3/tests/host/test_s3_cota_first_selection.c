#include "s3_cota_first_selection.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                                \
            ++failures;                                                                            \
        }                                                                                          \
    } while (0)

static companion_s3_cota_snapshot_t source(const char *hardware, const char *version,
                                           uint8_t image_byte) {
    companion_s3_cota_snapshot_t result = {
        .flags = COMPANION_S3_COTA_SNAPSHOT_FLAG_VALID | COMPANION_S3_COTA_SNAPSHOT_FLAG_CONFIRMED |
                 COMPANION_S3_COTA_SNAPSHOT_FLAG_TRUST_PRESENT,
        .boot_slot = 0U,
        .security_counter = 2U,
        .rollback_floor = 2U,
        .trust_epoch = 7U,
        .observed_timestamp_ms = 1000U,
    };
    memset(result.image_sha256, image_byte, sizeof(result.image_sha256));
    memset(result.trust_sha256, 0x55, sizeof(result.trust_sha256));
    memcpy(result.hardware, hardware, strlen(hardware) + 1U);
    memcpy(result.version, version, strlen(version) + 1U);
    return result;
}

int main(void) {
    companion_s3_cota_snapshot_t u5 = source("STM32U575", "u5-old", 0x11);
    companion_s3_cota_snapshot_t s3 = source("ESP32-S3-N16R8", "s3-old", 0x22);
    companion_s3_cota_first_source_t result;
    companion_s3_cota_first_source_t unchanged;
    companion_s3_cota_first_source_t changed;

    CHECK(companion_s3_cota_first_source_prepare(&u5, 1000U, &s3, "release", 7U, u5.trust_sha256,
                                                 1200U, &result));
    CHECK(strcmp(result.policy.environment, "release") == 0);
    CHECK(strcmp(result.policy.channel, "stable") == 0);
    CHECK(strcmp(result.policy.hardware[0], "STM32U575") == 0);
    CHECK(strcmp(result.policy.current_version[1], "s3-old") == 0);
    CHECK(result.policy.rollback_floor[0] == 2U && result.policy.rollback_floor[1] == 2U);
    CHECK(result.source_counter[0] == 2U && result.source_counter[1] == 2U);
    CHECK(result.source_sha256[0][0] == 0x11 && result.source_sha256[1][0] == 0x22);
    changed = result;
    changed.policy.keys[0].enabled = true;
    CHECK(companion_s3_cota_first_source_equal(&result, &changed));
    changed = result;
    changed.source_sha256[1][31] ^= 1U;
    CHECK(!companion_s3_cota_first_source_equal(&result, &changed));
    changed = result;
    changed.policy.current_version[0][0] ^= 1;
    CHECK(!companion_s3_cota_first_source_equal(&result, &changed));
    CHECK(!companion_s3_cota_first_source_equal(NULL, &result));

    memset(&unchanged, 0xa5, sizeof(unchanged));
    u5.security_counter = 3U;
    result = unchanged;
    CHECK(!companion_s3_cota_first_source_prepare(&u5, 1000U, &s3, "release", 7U, u5.trust_sha256,
                                                  1200U, &result));
    CHECK(memcmp(&result, &unchanged, sizeof(result)) == 0);
    u5 = source("STM32U575", "u5-old", 0x11);
    s3.security_counter = 3U;
    CHECK(!companion_s3_cota_first_source_prepare(&u5, 1000U, &s3, "release", 7U, u5.trust_sha256,
                                                  1200U, &result));
    s3 = source("ESP32-S3-N16R8", "s3-old", 0x22);

    s3.observed_timestamp_ms = (UINT64_C(1) << 32U) + 1000U;
    CHECK(companion_s3_cota_first_source_prepare(&u5, 1000U, &s3, "release", 7U, u5.trust_sha256,
                                                 (UINT64_C(1) << 32U) + 1200U, &result));
    s3 = source("ESP32-S3-N16R8", "s3-old", 0x22);

    memset(&unchanged, 0xa5, sizeof(unchanged));
    result = unchanged;
    CHECK(!companion_s3_cota_first_source_prepare(&u5, 1000U, &s3, "release", 7U, u5.trust_sha256,
                                                  3001U, &result));
    CHECK(memcmp(&result, &unchanged, sizeof(result)) == 0);
    CHECK(!companion_s3_cota_first_source_prepare(&u5, 1201U, &s3, "release", 7U, u5.trust_sha256,
                                                  1200U, &result));
    CHECK(!companion_s3_cota_first_source_prepare(&u5, 1000U, &s3, "beta", 7U, u5.trust_sha256,
                                                  1200U, &result));
    CHECK(!companion_s3_cota_first_source_prepare(&u5, 1000U, &s3, "release", 8U, u5.trust_sha256,
                                                  1200U, &result));
    memset(s3.image_sha256, 0, sizeof(s3.image_sha256));
    CHECK(!companion_s3_cota_first_source_prepare(&u5, 1000U, &s3, "release", 7U, u5.trust_sha256,
                                                  1200U, &result));
    s3 = source("ESP32-S3-N16R8", "s3-old", 0x22);
    s3.flags |= COMPANION_S3_COTA_SNAPSHOT_FLAG_ACTIVE;
    s3.active_transaction = 1U;
    memset(s3.active_package_sha256, 0x33, sizeof(s3.active_package_sha256));
    CHECK(!companion_s3_cota_first_source_prepare(&u5, 1000U, &s3, "release", 7U, u5.trust_sha256,
                                                  1200U, &result));
    s3 = source("ESP32-S3-N16R8", "s3-old", 0x22);
    u5.flags |= COMPANION_S3_COTA_SNAPSHOT_FLAG_DECISION_PRESENT;
    memset(u5.durable_decision_sha256, 0x44, sizeof(u5.durable_decision_sha256));
    CHECK(!companion_s3_cota_first_source_prepare(&u5, 1000U, &s3, "release", 7U, u5.trust_sha256,
                                                  1200U, &result));
    u5 = source("STM32U575", "u5-old", 0x11);
    CHECK(companion_s3_cota_first_source_prepare(&u5, 1000U, &s3, "development", 7U,
                                                 u5.trust_sha256, 1200U, &result));
    CHECK(strcmp(result.policy.channel, "development") == 0);

    u5.flags |= COMPANION_S3_COTA_SNAPSHOT_FLAG_ACTIVE;
    u5.active_transaction = 2U;
    uint8_t package[32];
    memset(package, 0x79, sizeof(package));
    memcpy(u5.active_package_sha256, package, sizeof(package));
    CHECK(companion_s3_cota_bound_source_prepare(&u5, 1000U, &s3, "release", 7U, u5.trust_sha256,
                                                 1200U, 2U, package, &result));
    CHECK(result.source_sha256[0][0] == 0x11U && result.source_sha256[1][0] == 0x22U);
    unchanged = result;
    CHECK(!companion_s3_cota_first_source_prepare(&u5, 1000U, &s3, "release", 7U, u5.trust_sha256,
                                                  1200U, &result));
    CHECK(!companion_s3_cota_bound_source_prepare(&u5, 1000U, &s3, "release", 7U, u5.trust_sha256,
                                                  1200U, 3U, package, &result));
    package[0] ^= 1U;
    CHECK(!companion_s3_cota_bound_source_prepare(&u5, 1000U, &s3, "release", 7U, u5.trust_sha256,
                                                  1200U, 2U, package, &result));
    package[0] ^= 1U;
    CHECK(!companion_s3_cota_bound_source_prepare(&u5, 1000U, &s3, "release", 7U, u5.trust_sha256,
                                                  3001U, 2U, package, &result));
    u5.flags |= COMPANION_S3_COTA_SNAPSHOT_FLAG_DECISION_PRESENT;
    memset(u5.durable_decision_sha256, 0x53, sizeof(u5.durable_decision_sha256));
    CHECK(!companion_s3_cota_bound_source_prepare(&u5, 1000U, &s3, "release", 7U, u5.trust_sha256,
                                                  1200U, 2U, package, &result));
    CHECK(memcmp(&result, &unchanged, sizeof(result)) == 0);

    uint8_t decision[32];
    memset(decision, 0x53, sizeof(decision));
    s3 = source("ESP32-S3-N16R8", "s3-measured-observer", 0x5a);
    s3.security_counter = s3.rollback_floor = 3U;
    CHECK(companion_s3_cota_terminal_source_prepare(&u5, 1000U, &s3, "release", 7U, u5.trust_sha256,
                                                    1200U, 2U, package, decision, &result));
    CHECK(result.source_sha256[1][0] == 0x5aU && result.policy.rollback_floor[1] == 3U);
    CHECK(strcmp(result.policy.current_version[1], "s3-measured-observer") == 0);
    unchanged = result;
    CHECK(!companion_s3_cota_terminal_source_prepare(
        &u5, 1000U, &s3, "release", 7U, u5.trust_sha256, 3001U, 2U, package, decision, &result));
    decision[31] ^= 1U;
    CHECK(!companion_s3_cota_terminal_source_prepare(
        &u5, 1000U, &s3, "release", 7U, u5.trust_sha256, 1200U, 2U, package, decision, &result));
    decision[31] ^= 1U;
    s3.rollback_floor = 2U;
    CHECK(!companion_s3_cota_terminal_source_prepare(
        &u5, 1000U, &s3, "release", 7U, u5.trust_sha256, 1200U, 2U, package, decision, &result));
    CHECK(memcmp(&result, &unchanged, sizeof(result)) == 0);

    u5 = source("STM32U575", "u5-old", 0x11);
    s3 = source("ESP32-S3-N16R8", "s3-old", 0x22);
    u5.trust_epoch = 0U;
    s3.trust_epoch = 0U;
    result = (companion_s3_cota_first_source_t){0};
    CHECK(companion_s3_cota_first_source_prepare(&u5, 1000U, &s3, "release", 0U, u5.trust_sha256,
                                                 1200U, &result));
    CHECK(strcmp(result.policy.channel, "stable") == 0);
    CHECK(result.source_counter[0] == 2U && result.source_counter[1] == 2U);
    CHECK(!companion_s3_cota_first_source_prepare(&u5, 1000U, &s3, "release", 1U, u5.trust_sha256,
                                                  1200U, &result));
    s3.trust_sha256[0] ^= 1U;
    CHECK(!companion_s3_cota_first_source_prepare(&u5, 1000U, &s3, "release", 0U, u5.trust_sha256,
                                                  1200U, &result));
    s3.trust_sha256[0] ^= 1U;
    memset(u5.trust_sha256, 0, sizeof(u5.trust_sha256));
    CHECK(!companion_s3_cota_first_source_prepare(&u5, 1000U, &s3, "release", 0U, u5.trust_sha256,
                                                  1200U, &result));

    if (failures != 0) {
        fprintf(stderr, "first source policy checks failed: %d\n", failures);
        return 1;
    }
    puts("first source policy checks passed");
    return 0;
}
