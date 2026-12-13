#ifndef COMPANION_S3_COTA_TRUSTED_FACTS_H
#define COMPANION_S3_COTA_TRUSTED_FACTS_H

#include "s3_cota_snapshot.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    bool secure_boot_enabled;
    bool flash_encryption_enabled;
    bool flash_encryption_release;
    uint8_t boot_slot;
    uint8_t trial_attempts;
    uint32_t security_counter;
    uint32_t rollback_floor;
    uint32_t trust_epoch;
    uint32_t active_transaction;
    uint64_t observed_timestamp_ms;
    uint8_t image_sha256[32];
    uint8_t trust_sha256[32];
    uint8_t active_package_sha256[32];
    uint8_t durable_decision_sha256[32];
    const char *hardware;
    const char *version;
    bool decision_present;
    bool active;
    bool confirmed;
    bool candidate_running;
} companion_s3_cota_trusted_facts_t;

/* Converts already-authenticated target facts into the fixed SNAPSHOT wire
 * model. No client input is accepted and no missing fact is synthesized. */
bool companion_s3_cota_trusted_facts_build(const companion_s3_cota_trusted_facts_t *facts,
                                           companion_s3_cota_snapshot_t *snapshot);

#endif
