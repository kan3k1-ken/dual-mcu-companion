#include "u5_cota_deployment.h"

#include <string.h>
#include <tinycrypt/constants.h>
#include <tinycrypt/sha256.h>

static const char signature_domain[] = "COTA-DEPLOYMENT-V1";
static const char bus_profile[] =
    "COTA-BUS-V1;U5=STM32U575,USART3,PC10,PC11;S3=ESP32-S3,UART1,GPIO17,GPIO18;"
    "115200,460800;physical-trusted-fixed-assembly";

static bool all_zero(const uint8_t *bytes, size_t count) {
    uint8_t value = 0U;
    for (size_t i = 0U; i < count; ++i) {
        value |= bytes[i];
    }
    return value == 0U;
}

static bool hash_bytes(const void *bytes, size_t count, uint8_t hash[32]) {
    struct tc_sha256_state_struct sha;
    return tc_sha256_init(&sha) == TC_CRYPTO_SUCCESS &&
           tc_sha256_update(&sha, bytes, count) == TC_CRYPTO_SUCCESS &&
           tc_sha256_final(hash, &sha) == TC_CRYPTO_SUCCESS;
}

static bool facts_valid(const companion_u5_cota_deployment_config_t *config,
                        const companion_u5_cota_deployment_facts_t *facts) {
    return facts->release_protected && !all_zero(facts->uid, sizeof(facts->uid)) &&
           memcmp(facts->boot_root, config->u5_root, sizeof(facts->boot_root)) == 0;
}

static bool same_facts(const companion_u5_cota_deployment_facts_t *left,
                       const companion_u5_cota_deployment_facts_t *right) {
    return left->release_protected && right->release_protected &&
           memcmp(left->uid, right->uid, sizeof(left->uid)) == 0 &&
           memcmp(left->boot_root, right->boot_root, sizeof(left->boot_root)) == 0;
}

static bool read_inputs(const companion_u5_cota_deployment_config_t *config,
                        uint8_t records[2][288], uint8_t key[65]) {
    uint8_t key_hash[32];
    return config->read_witness(config->context, 0U, records[0]) &&
           config->read_witness(config->context, 1U, records[1]) &&
           memcmp(records[0], records[1], sizeof(records[0])) == 0 &&
           config->read_key(config->context, key) && hash_bytes(key, 65U, key_hash) &&
           memcmp(key_hash, config->cota_root, sizeof(key_hash)) == 0;
}

static bool witness_valid(const companion_u5_cota_deployment_config_t *config,
                          const companion_u5_cota_deployment_facts_t *facts,
                          const uint8_t record[288], const uint8_t key[65]) {
    static const uint8_t prefix[16] = {'C', 'D', 'P', '1', 1U, 0U, 0x20U, 1U,
                                       1U,  0U,  0U,  0U,  3U, 0U, 0U,    0U};
    uint8_t bus_hash[32];
    uint8_t digest[32];
    struct tc_sha256_state_struct sha;
    if (memcmp(record, prefix, sizeof(prefix)) != 0 ||
        memcmp(record + 16U, facts->uid, sizeof(facts->uid)) != 0 || (record[28U] & 1U) != 0U ||
        all_zero(record + 28U, 6U) || !all_zero(record + 34U, 6U) ||
        memcmp(record + 40U, config->s3_root, 32U) != 0 ||
        memcmp(record + 72U, facts->boot_root, 32U) != 0 ||
        memcmp(record + 104U, config->cota_root, 32U) != 0 ||
        !hash_bytes(bus_profile, sizeof(bus_profile) - 1U, bus_hash) ||
        memcmp(record + 136U, bus_hash, sizeof(bus_hash)) != 0 || all_zero(record + 168U, 32U) ||
        !all_zero(record + 200U, 24U)) {
        return false;
    }
    return tc_sha256_init(&sha) == TC_CRYPTO_SUCCESS &&
           tc_sha256_update(&sha, (const uint8_t *)signature_domain, sizeof(signature_domain)) ==
               TC_CRYPTO_SUCCESS &&
           tc_sha256_update(&sha, record, 224U) == TC_CRYPTO_SUCCESS &&
           tc_sha256_final(digest, &sha) == TC_CRYPTO_SUCCESS &&
           companion_u5_cota_verify_es256(key, 65U, digest, sizeof(digest), record + 224U, 64U);
}

bool companion_u5_cota_deployment_init(companion_u5_cota_deployment_t *provider,
                                       const companion_u5_cota_deployment_config_t *config) {
    uint8_t records[2][288] = {{0U}};
    uint8_t key[65] = {0U};
    companion_u5_cota_deployment_facts_t after = {0};
    if (provider == NULL) {
        return false;
    }
    memset(provider, 0, sizeof(*provider));
    if (config == NULL || config->read_facts == NULL || config->read_witness == NULL ||
        config->read_key == NULL || all_zero(config->cota_root, 32U) ||
        all_zero(config->u5_root, 32U) || all_zero(config->s3_root, 32U)) {
        return false;
    }
    provider->config = *config;
    if (!config->read_facts(config->context, &provider->startup_facts) ||
        !facts_valid(config, &provider->startup_facts) || !read_inputs(config, records, key) ||
        !witness_valid(config, &provider->startup_facts, records[0], key) ||
        !hash_bytes(records[0], sizeof(records[0]), provider->witness_hash)) {
        return false;
    }
    /* Authenticate once, then close startup read races with the live path. */
    provider->authenticated = true;
    bool physical = false;
    bool security = false;
    bool ok = config->read_facts(config->context, &after) &&
              same_facts(&provider->startup_facts, &after) &&
              companion_u5_cota_deployment_read(provider, 1U, 0U, &physical, &security);
    provider->authenticated = ok;
    return ok;
}

bool companion_u5_cota_deployment_read(void *context, uint32_t transaction, uint32_t now_ms,
                                       bool *physical_binding_verified,
                                       bool *release_security_verified) {
    companion_u5_cota_deployment_t *provider = context;
    companion_u5_cota_deployment_facts_t before = {0};
    companion_u5_cota_deployment_facts_t after = {0};
    uint8_t records[2][288] = {{0U}};
    uint8_t key[65] = {0U};
    uint8_t hash[32];
    (void)now_ms;
    if (physical_binding_verified != NULL) {
        *physical_binding_verified = false;
    }
    if (release_security_verified != NULL) {
        *release_security_verified = false;
    }
    if (provider == NULL || physical_binding_verified == NULL ||
        release_security_verified == NULL || transaction == 0U || !provider->authenticated) {
        return false;
    }
    const companion_u5_cota_deployment_config_t *config = &provider->config;
    if (!config->read_facts(config->context, &before) ||
        !same_facts(&before, &provider->startup_facts) || !read_inputs(config, records, key) ||
        !hash_bytes(records[0], sizeof(records[0]), hash) ||
        memcmp(hash, provider->witness_hash, sizeof(hash)) != 0 ||
        !config->read_facts(config->context, &after) || !same_facts(&before, &after)) {
        return false;
    }
    *physical_binding_verified = true;
    *release_security_verified = true;
    return true;
}
