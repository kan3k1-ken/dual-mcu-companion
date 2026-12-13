#ifndef COMPANION_S3_COTA_PAIR_COMMISSION_H
#define COMPANION_S3_COTA_PAIR_COMMISSION_H

#include "s3_cota_pair_record.h"

#define COMPANION_S3_PAIR_PROBE_BYTES 24U
#define COMPANION_S3_PAIR_HELLO_BYTES 239U
#define COMPANION_S3_PAIR_COMMAND_BYTES 90U
#define COMPANION_S3_PAIR_RESULT_BYTES 84U
#define COMPANION_S3_PAIR_COMMAND_TIMEOUT_MS 5000U

/* Cold maintenance only, same serialized internal-stack owner. The target
 * independently proves native security, confirmed clean source, exact local
 * MAC, pinned public configuration and current idle/power/safety permissions.
 * NULL record asks whether a new exchange may start; a non-NULL record is the
 * exact authenticated one-time write and must be rechecked on every effect.
 * Entropy must come from an actually enabled hardware entropy source. */
typedef bool (*companion_s3_pair_eligible_fn)(void *, const s3_cota_pair_record_t *);
typedef int (*companion_s3_pair_random_fn)(void *, unsigned char *, size_t);
typedef companion_s3_cota_pair_install_result_t (*companion_s3_pair_install_fn)(
    void *, const s3_cota_pair_record_t *, companion_s3_cota_pair_install_guard_fn, void *);
typedef bool (*companion_s3_pair_read_fn)(void *, s3_cota_pair_record_t *);
typedef bool (*companion_s3_pair_clock_fn)(void *, uint32_t *);

typedef struct {
    uint32_t generation;
    uint8_t key_id[8], s3_mac[6], u5_uid[12], host_public[65], binding[32];
    companion_s3_pair_eligible_fn eligible;
    companion_s3_pair_random_fn random;
    companion_s3_pair_install_fn install;
    companion_s3_pair_read_fn read;
    companion_s3_pair_clock_fn clock;
    void *context;
} companion_s3_pair_commission_config_t;

typedef struct {
    companion_s3_pair_commission_config_t config;
    uint8_t hello[COMPANION_S3_PAIR_HELLO_BYTES];
    uint8_t material[61];
    s3_cota_pair_record_t record;
    uint32_t started_ms;
    bool initialized, awaiting, authenticated;
} companion_s3_pair_commission_t;

/* No UART, SDK storage, tasks or logs in this core. Config/source/probe are
 * copied; inputs/outputs must not alias owner storage. Begin accepts only an
 * idle owner and never displaces a pending or uncertain exchange. */
bool companion_s3_pair_commission_begin(companion_s3_pair_commission_t *,
                                        const companion_s3_pair_commission_config_t *,
                                        const uint8_t source_sha256[32], const uint8_t probe[24],
                                        uint8_t hello[239]);

/* Exactly one authenticated command per fresh exchange. Invalid input invokes
 * no writer and emits no result. Success means an authenticated result packet,
 * whose status may still be REFUSED/UNCERTAIN; never paired OTA acceptance.
 * PRESENT/INSTALLED is emitted only after independent exact protected reload.
 * Caller sends the result before reloading its normal pair/session owner. */
bool companion_s3_pair_commission_apply(companion_s3_pair_commission_t *, const uint8_t command[90],
                                        uint8_t result[84]);
void companion_s3_pair_commission_clear(companion_s3_pair_commission_t *);

#endif
