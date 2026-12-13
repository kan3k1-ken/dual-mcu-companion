#include "s3_cota_snapshot.h"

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

int main(void) {
    companion_s3_cota_source_expected_t expected = {
        .transaction = 0x11223344U,
        .security_counter = 5U,
        .rollback_floor = 5U,
        .trust_epoch = 3U,
        .hardware = "ESP32-S3-N16R8",
        .version = "1.0.0",
    };
    companion_s3_cota_snapshot_t source = {
        .flags = COMPANION_S3_COTA_SNAPSHOT_FLAG_VALID |
                 COMPANION_S3_COTA_SNAPSHOT_FLAG_TRUST_PRESENT |
                 COMPANION_S3_COTA_SNAPSHOT_FLAG_ACTIVE | COMPANION_S3_COTA_SNAPSHOT_FLAG_CONFIRMED,
        .boot_slot = 0U,
        .security_counter = 5U,
        .rollback_floor = 5U,
        .trust_epoch = 3U,
        .active_transaction = 0x11223344U,
        .observed_timestamp_ms = 1000U,
        .hardware = "ESP32-S3-N16R8",
        .version = "1.0.0",
    };
    companion_s3_cota_snapshot_t changed;
    companion_s3_cota_source_expected_t wrong;

    memset(expected.image_sha256, 0x11, sizeof(expected.image_sha256));
    memset(expected.trust_sha256, 0x22, sizeof(expected.trust_sha256));
    memset(expected.package_sha256, 0x33, sizeof(expected.package_sha256));
    memcpy(source.image_sha256, expected.image_sha256, sizeof(source.image_sha256));
    memcpy(source.trust_sha256, expected.trust_sha256, sizeof(source.trust_sha256));
    memcpy(source.active_package_sha256, expected.package_sha256,
           sizeof(source.active_package_sha256));

    CHECK(companion_s3_cota_snapshot_matches_source(&source, &expected, 1000U));
    CHECK(companion_s3_cota_snapshot_matches_source(&source, &expected, 3000U));
    CHECK(!companion_s3_cota_snapshot_matches_source(&source, &expected, 3001U));
    CHECK(!companion_s3_cota_snapshot_matches_source(&source, &expected, 999U));

    changed = source;
    changed.flags &= (uint16_t)~COMPANION_S3_COTA_SNAPSHOT_FLAG_ACTIVE;
    changed.active_transaction = 0U;
    memset(changed.active_package_sha256, 0, sizeof(changed.active_package_sha256));
    CHECK(!companion_s3_cota_snapshot_matches_source(&changed, &expected, 1000U));
    changed = source;
    changed.flags &= (uint16_t)~COMPANION_S3_COTA_SNAPSHOT_FLAG_CONFIRMED;
    changed.flags |= COMPANION_S3_COTA_SNAPSHOT_FLAG_CANDIDATE_RUNNING;
    changed.candidate_running = true;
    changed.trial_attempts = 1U;
    CHECK(!companion_s3_cota_snapshot_matches_source(&changed, &expected, 1000U));
    changed = source;
    changed.flags |= COMPANION_S3_COTA_SNAPSHOT_FLAG_DECISION_PRESENT;
    memset(changed.durable_decision_sha256, 0x44, sizeof(changed.durable_decision_sha256));
    CHECK(!companion_s3_cota_snapshot_matches_source(&changed, &expected, 1000U));
    changed = source;
    changed.trial_attempts = 1U;
    CHECK(!companion_s3_cota_snapshot_matches_source(&changed, &expected, 1000U));

    wrong = expected;
    ++wrong.transaction;
    CHECK(!companion_s3_cota_snapshot_matches_source(&source, &wrong, 1000U));
    wrong = expected;
    ++wrong.security_counter;
    CHECK(!companion_s3_cota_snapshot_matches_source(&source, &wrong, 1000U));
    wrong = expected;
    wrong.image_sha256[0] ^= 1U;
    CHECK(!companion_s3_cota_snapshot_matches_source(&source, &wrong, 1000U));
    wrong = expected;
    wrong.package_sha256[0] ^= 1U;
    CHECK(!companion_s3_cota_snapshot_matches_source(&source, &wrong, 1000U));
    wrong = expected;
    wrong.trust_sha256[0] ^= 1U;
    CHECK(!companion_s3_cota_snapshot_matches_source(&source, &wrong, 1000U));
    wrong = expected;
    strcpy(wrong.version, "1.0.1");
    CHECK(!companion_s3_cota_snapshot_matches_source(&source, &wrong, 1000U));
    wrong = expected;
    wrong.security_counter = 4U;
    CHECK(!companion_s3_cota_snapshot_matches_source(&source, &wrong, 1000U));

    if (failures != 0) {
        fprintf(stderr, "source SNAPSHOT checks failed: %d\n", failures);
        return 1;
    }
    puts("source SNAPSHOT checks passed");
    return 0;
}
