#include "s3_cota_first_selection.h"

#include <string.h>

static bool copy_text(char destination[65], const char *source) {
    const char *end = source == NULL ? NULL : memchr(source, '\0', 32U);
    if (end == NULL || end == source) {
        return false;
    }
    memcpy(destination, source, (size_t)(end - source) + 1U);
    return true;
}

static bool confirmed_source(const companion_s3_cota_snapshot_t *snapshot, const char *hardware,
                             uint32_t transaction, bool terminal) {
    const uint16_t required = COMPANION_S3_COTA_SNAPSHOT_FLAG_VALID |
                              COMPANION_S3_COTA_SNAPSHOT_FLAG_CONFIRMED |
                              COMPANION_S3_COTA_SNAPSHOT_FLAG_TRUST_PRESENT |
                              (transaction ? COMPANION_S3_COTA_SNAPSHOT_FLAG_ACTIVE : 0U) |
                              (terminal ? COMPANION_S3_COTA_SNAPSHOT_FLAG_DECISION_PRESENT : 0U);
    return snapshot != NULL && companion_s3_cota_snapshot_validate(snapshot) &&
           snapshot->flags == required && snapshot->active_transaction == transaction &&
           snapshot->trial_attempts == 0U && !snapshot->candidate_running &&
           snapshot->security_counter == snapshot->rollback_floor &&
           strcmp(snapshot->hardware, hardware) == 0;
}

static bool prepare(const companion_s3_cota_snapshot_t *u5, uint32_t u5_received_at_ms,
                    const companion_s3_cota_snapshot_t *s3, const char *environment,
                    uint32_t trust_epoch, const uint8_t trust_sha256[32], uint64_t now_ms,
                    uint32_t transaction, const uint8_t package_sha256[32],
                    const uint8_t decision_sha256[32], companion_s3_cota_first_source_t *out) {
    companion_s3_cota_first_source_t candidate = {0};
    if (out == NULL || environment == NULL || trust_sha256 == NULL ||
        (strcmp(environment, "development") != 0 && strcmp(environment, "release") != 0) ||
        !confirmed_source(u5, "STM32U575", transaction, decision_sha256 != NULL) ||
        !confirmed_source(s3, "ESP32-S3-N16R8", 0U, false) ||
        (transaction != 0U &&
         (package_sha256 == NULL || memcmp(u5->active_package_sha256, package_sha256, 32U) != 0)) ||
        (decision_sha256 != NULL &&
         memcmp(u5->durable_decision_sha256, decision_sha256, 32U) != 0) ||
        (uint32_t)((uint32_t)now_ms - u5_received_at_ms) > COMPANION_S3_COTA_SNAPSHOT_FRESH_MS ||
        s3->observed_timestamp_ms > now_ms ||
        now_ms - s3->observed_timestamp_ms > COMPANION_S3_COTA_SNAPSHOT_FRESH_MS ||
        u5->trust_epoch != trust_epoch || s3->trust_epoch != trust_epoch ||
        memcmp(u5->trust_sha256, trust_sha256, 32U) != 0 ||
        memcmp(s3->trust_sha256, trust_sha256, 32U) != 0) {
        return false;
    }
    memcpy(candidate.policy.environment, environment, strlen(environment) + 1U);
    if (strcmp(environment, "release") == 0) {
        memcpy(candidate.policy.channel, "stable", sizeof("stable"));
    } else {
        memcpy(candidate.policy.channel, "development", sizeof("development"));
    }
    if (!copy_text(candidate.policy.hardware[0], u5->hardware) ||
        !copy_text(candidate.policy.hardware[1], s3->hardware) ||
        !copy_text(candidate.policy.current_version[0], u5->version) ||
        !copy_text(candidate.policy.current_version[1], s3->version)) {
        return false;
    }
    candidate.policy.rollback_floor[0] = u5->rollback_floor;
    candidate.policy.rollback_floor[1] = s3->rollback_floor;
    memcpy(candidate.source_sha256[0], u5->image_sha256, 32U);
    memcpy(candidate.source_sha256[1], s3->image_sha256, 32U);
    candidate.source_counter[0] = u5->security_counter;
    candidate.source_counter[1] = s3->security_counter;
    *out = candidate;
    return true;
}

bool companion_s3_cota_first_source_prepare(const companion_s3_cota_snapshot_t *u5,
                                            uint32_t u5_received_at_ms,
                                            const companion_s3_cota_snapshot_t *s3,
                                            const char *environment, uint32_t trust_epoch,
                                            const uint8_t trust_sha256[32], uint64_t now_ms,
                                            companion_s3_cota_first_source_t *out) {
    return prepare(u5, u5_received_at_ms, s3, environment, trust_epoch, trust_sha256, now_ms, 0U,
                   NULL, NULL, out);
}

bool companion_s3_cota_bound_source_prepare(const companion_s3_cota_snapshot_t *u5,
                                            uint32_t u5_received_at_ms,
                                            const companion_s3_cota_snapshot_t *s3,
                                            const char *environment, uint32_t trust_epoch,
                                            const uint8_t trust_sha256[32], uint64_t now_ms,
                                            uint32_t transaction, const uint8_t package_sha256[32],
                                            companion_s3_cota_first_source_t *out) {
    return transaction != 0U &&
           prepare(u5, u5_received_at_ms, s3, environment, trust_epoch, trust_sha256, now_ms,
                   transaction, package_sha256, NULL, out);
}

bool companion_s3_cota_terminal_source_prepare(
    const companion_s3_cota_snapshot_t *u5, uint32_t u5_received_at_ms,
    const companion_s3_cota_snapshot_t *s3, const char *environment, uint32_t trust_epoch,
    const uint8_t trust_sha256[32], uint64_t now_ms, uint32_t transaction,
    const uint8_t package_sha256[32], const uint8_t decision_sha256[32],
    companion_s3_cota_first_source_t *out) {
    return transaction != 0U && trust_epoch != 0U && decision_sha256 != NULL &&
           prepare(u5, u5_received_at_ms, s3, environment, trust_epoch, trust_sha256, now_ms,
                   transaction, package_sha256, decision_sha256, out);
}

bool companion_s3_cota_first_source_equal(const companion_s3_cota_first_source_t *left,
                                          const companion_s3_cota_first_source_t *right) {
    return left != NULL && right != NULL &&
           memcmp(left->source_sha256, right->source_sha256, sizeof(left->source_sha256)) == 0 &&
           memcmp(left->source_counter, right->source_counter, sizeof(left->source_counter)) == 0 &&
           memcmp(left->policy.environment, right->policy.environment,
                  sizeof(left->policy.environment)) == 0 &&
           memcmp(left->policy.channel, right->policy.channel, sizeof(left->policy.channel)) == 0 &&
           memcmp(left->policy.hardware, right->policy.hardware, sizeof(left->policy.hardware)) ==
               0 &&
           memcmp(left->policy.current_version, right->policy.current_version,
                  sizeof(left->policy.current_version)) == 0 &&
           memcmp(left->policy.rollback_floor, right->policy.rollback_floor,
                  sizeof(left->policy.rollback_floor)) == 0;
}
