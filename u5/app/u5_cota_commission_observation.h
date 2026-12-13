#ifndef COMPANION_U5_COTA_COMMISSION_OBSERVATION_H
#define COMPANION_U5_COTA_COMMISSION_OBSERVATION_H

#include <stdint.h>

/* Read-only per-boot evidence. It is never an admission or authorization input. */
typedef struct {
    uint32_t schema;
    uint32_t result;
    /* OPTR, WRP1A/B, boot0/1, OPTLOCK, VTOR, KiB, native-valid, boot-hash-valid. */
    uint32_t native[10];
    /* measured-valid, signed counter, rollback floor, confirmed, no-pending-swap. */
    uint32_t source[5];
    /* selected-valid, generation, epoch, selected-slot. */
    uint32_t trust[4];
    uint8_t uid[12];
    uint8_t boot_hash[32];
    uint8_t boot_root[32];
    uint8_t cota_root[32];
    uint8_t trust_hash[2][32];
    uint8_t image_hash[32];
} companion_u5_cota_commission_observation_t;

#endif
