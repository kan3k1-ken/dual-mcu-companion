#ifndef U5_COTA_PAIR_COMMISSION_H
#define U5_COTA_PAIR_COMMISSION_H

#include "u5_cota_pair_record.h"

#define U5_PAIR_PROBE_BYTES 24U
#define U5_PAIR_HELLO_BYTES 239U
#define U5_PAIR_COMMAND_BYTES 90U
#define U5_PAIR_RESULT_BYTES 84U
#define U5_PAIR_TIMEOUT_MS 5000U

/* Direct trusted local maintenance only, one serialized owner. The target
 * independently proves current native protection/UID/source/idle/power/safety.
 * RNG callback returns 1 only for fresh hardware entropy. No external ECC
 * operation may change TinyCrypt's global RNG while begin is running. */
typedef bool (*u5_pair_eligible_fn)(void *, const u5_cota_pair_record_t *);
typedef int (*u5_pair_random_fn)(void *, uint8_t *, size_t);
typedef bool (*u5_pair_clock_fn)(void *, uint32_t *);
typedef u5_cota_pair_install_result_t (*u5_pair_install_fn)(void *, const u5_cota_pair_record_t *,
                                                            u5_cota_pair_install_guard_fn, void *);
typedef bool (*u5_pair_read_fn)(void *, u5_cota_pair_record_t *);

typedef struct {
    uint32_t generation;
    uint8_t key_id[8], s3_mac[6], u5_uid[12], host_public[65], binding[32];
    u5_pair_eligible_fn eligible;
    u5_pair_random_fn random;
    u5_pair_clock_fn clock;
    u5_pair_install_fn install;
    u5_pair_read_fn read;
    void *context;
} u5_pair_commission_config_t;

typedef struct {
    u5_pair_commission_config_t config;
    uint8_t hello[U5_PAIR_HELLO_BYTES], material[61];
    u5_cota_pair_record_t record;
    uint32_t started_ms;
    bool initialized, awaiting, authenticated;
} u5_pair_commission_t;

/* Inputs/outputs must not alias owner storage. No pending exchange displacement.
 * Apply consumes exactly one command and wipes the owner's secret state.
 * A true return means a public authenticated result was produced; inspect its
 * status. Only PRESENT/INSTALLED proves an independent exact two-copy reload,
 * never a successful bilateral pairing or an accepted OTA. */
bool u5_pair_commission_begin(u5_pair_commission_t *, const u5_pair_commission_config_t *,
                              const uint8_t source[32], const uint8_t probe[24],
                              uint8_t hello[239]);
bool u5_pair_commission_apply(u5_pair_commission_t *, const uint8_t command[90],
                              uint8_t result[84]);
void u5_pair_commission_clear(u5_pair_commission_t *);

#endif
