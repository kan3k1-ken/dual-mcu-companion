#ifndef COMPANION_U5_COTA_DEPLOYMENT_H
#define COMPANION_U5_COTA_DEPLOYMENT_H

#include "u5_cota_crypto.h"

#define COMPANION_U5_COTA_DEPLOYMENT_BYTES 288U
#define COMPANION_U5_COTA_DEPLOYMENT_SLOTS 2U

typedef struct {
    uint8_t uid[12];
    uint8_t boot_root[COMPANION_U5_COTA_HASH_BYTES];
    bool release_protected;
} companion_u5_cota_deployment_facts_t;

typedef struct {
    void *context;
    bool (*read_facts)(void *context, companion_u5_cota_deployment_facts_t *facts);
    bool (*read_witness)(void *context, uint8_t slot, uint8_t record[288]);
    bool (*read_key)(void *context, uint8_t key[65]);
    uint8_t cota_root[32];
    uint8_t u5_root[32];
    uint8_t s3_root[32];
} companion_u5_cota_deployment_config_t;

typedef struct {
    companion_u5_cota_deployment_config_t config;
    companion_u5_cota_deployment_facts_t startup_facts;
    uint8_t witness_hash[32];
    bool authenticated;
} companion_u5_cota_deployment_t;

/* Call once before scheduler startup, using only target-owned readers/pins. */
bool companion_u5_cota_deployment_init(companion_u5_cota_deployment_t *provider,
                                       const companion_u5_cota_deployment_config_t *config);
/* Fresh bounded reads only; no ES256, allocation, writes or peer authority. */
bool companion_u5_cota_deployment_read(void *context, uint32_t transaction, uint32_t now_ms,
                                       bool *physical_binding_verified,
                                       bool *release_security_verified);

#endif
