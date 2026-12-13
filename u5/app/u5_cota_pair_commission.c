#include "u5_cota_pair_commission.h"
#include "u5_cota_pair_auth.h"

#include <stdatomic.h>
#include <string.h>
#include <tinycrypt/aes.h>
#include <tinycrypt/ccm_mode.h>
#include <tinycrypt/constants.h>
#include <tinycrypt/ecc_dh.h>
#include <tinycrypt/hmac.h>
#include <tinycrypt/sha256.h>

static const uint8_t binding_domain[] = "COTA-PAIR-COMMISSION-BINDING-V1";
static const uint8_t hkdf_info[] = "COTA-PAIR-COMMISSION-V1";
static const uint8_t ack_domain[] = "COTA-PAIR-COMMISSION-ACK-V1";
static atomic_flag ecc_busy = ATOMIC_FLAG_INIT;
static const u5_pair_commission_config_t *rng_owner;

static void wipe(void *buffer, size_t bytes) {
    volatile uint8_t *p = buffer;
    while (bytes-- != 0U)
        *p++ = 0U;
}
static bool equal(const uint8_t *a, const uint8_t *b, size_t bytes) {
    uint8_t different = 0U;
    for (size_t i = 0U; i < bytes; ++i)
        different |= a[i] ^ b[i];
    return different == 0U;
}
static bool nonzero(const uint8_t *p, size_t bytes) {
    uint8_t value = 0U;
    for (size_t i = 0U; i < bytes; ++i)
        value |= p[i];
    return value != 0U;
}
static void put32(uint8_t *p, uint32_t value) {
    for (unsigned i = 0U; i < 4U; ++i)
        p[i] = (uint8_t)(value >> (8U * i));
}
static uint32_t le32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8U | (uint32_t)p[2] << 16U | (uint32_t)p[3] << 24U;
}
static uint32_t crc32(const uint8_t *p, size_t bytes) {
    uint32_t crc = UINT32_MAX;
    for (size_t i = 0U; i < bytes; ++i) {
        crc ^= p[i];
        for (unsigned bit = 0U; bit < 8U; ++bit)
            crc = (crc >> 1U) ^ ((crc & 1U) != 0U ? UINT32_C(0xedb88320) : 0U);
    }
    return ~crc;
}
static bool hash(const uint8_t *data, size_t bytes, uint8_t output[32]) {
    struct tc_sha256_state_struct state;
    const bool ok = tc_sha256_init(&state) == TC_CRYPTO_SUCCESS &&
                    tc_sha256_update(&state, data, bytes) == TC_CRYPTO_SUCCESS &&
                    tc_sha256_final(output, &state) == TC_CRYPTO_SUCCESS;
    wipe(&state, sizeof(state));
    return ok;
}
static bool hmac(const uint8_t key[32], const uint8_t *data, size_t bytes, uint8_t output[32]) {
    struct tc_hmac_state_struct state;
    const bool ok = bytes <= UINT32_MAX && tc_hmac_set_key(&state, key, 32U) == TC_CRYPTO_SUCCESS &&
                    tc_hmac_init(&state) == TC_CRYPTO_SUCCESS &&
                    tc_hmac_update(&state, data, (unsigned)bytes) == TC_CRYPTO_SUCCESS &&
                    tc_hmac_final(output, 32U, &state) == TC_CRYPTO_SUCCESS;
    wipe(&state, sizeof(state));
    return ok;
}
static bool derive(const uint8_t salt[32], const uint8_t secret[32], uint8_t material[61]) {
    uint8_t prk[32], block[32], input[32U + sizeof(hkdf_info) + 1U];
    bool ok = hmac(salt, secret, 32U, prk);
    memcpy(input, hkdf_info, sizeof(hkdf_info));
    input[sizeof(hkdf_info)] = 1U;
    ok = ok && hmac(prk, input, sizeof(hkdf_info) + 1U, block);
    if (ok) {
        memcpy(material, block, 32U);
        memcpy(input, block, 32U);
        memcpy(input + 32U, hkdf_info, sizeof(hkdf_info));
        input[32U + sizeof(hkdf_info)] = 2U;
        ok = hmac(prk, input, sizeof(input), block);
        if (ok)
            memcpy(material + 32U, block, 29U);
    }
    wipe(prk, sizeof(prk));
    wipe(block, sizeof(block));
    wipe(input, sizeof(input));
    return ok;
}
static bool binding_valid(const u5_pair_commission_config_t *c) {
    uint8_t body[sizeof(binding_domain) + 4U + 6U + 12U + 8U + 65U], digest[32];
    size_t at = sizeof(binding_domain);
    memcpy(body, binding_domain, at);
    put32(body + at, c->generation);
    at += 4U;
    memcpy(body + at, c->s3_mac, 6U);
    at += 6U;
    memcpy(body + at, c->u5_uid, 12U);
    at += 12U;
    memcpy(body + at, c->key_id, 8U);
    at += 8U;
    memcpy(body + at, c->host_public, 65U);
    return hash(body, sizeof(body), digest) && equal(digest, c->binding, 32U);
}
static int random_bridge(uint8_t *out, unsigned bytes) {
    return rng_owner != NULL && rng_owner->eligible(rng_owner->context, NULL) &&
           rng_owner->random(rng_owner->context, out, bytes) == 1;
}
void u5_pair_commission_clear(u5_pair_commission_t *o) {
    if (o != NULL)
        wipe(o, sizeof(*o));
}

bool u5_pair_commission_begin(u5_pair_commission_t *o, const u5_pair_commission_config_t *c,
                              const uint8_t source[32], const uint8_t probe[24],
                              uint8_t hello[239]) {
    if (hello != NULL)
        memset(hello, 0, U5_PAIR_HELLO_BYTES);
    if (o == NULL || c == NULL || source == NULL || probe == NULL || hello == NULL ||
        o->initialized || c->generation == 0U || c->eligible == NULL || c->random == NULL ||
        c->clock == NULL || c->install == NULL || c->read == NULL || !nonzero(c->key_id, 8U) ||
        !nonzero(c->s3_mac, 6U) || (c->s3_mac[0] & 1U) != 0U || !nonzero(c->u5_uid, 12U) ||
        c->host_public[0] != 4U || !binding_valid(c) || !nonzero(source, 32U) ||
        memcmp(probe, "CPQ1", 4U) != 0 || !nonzero(probe + 4U, 16U) ||
        le32(probe + 20U) != crc32(probe, 20U) || !c->eligible(c->context, NULL) ||
        atomic_flag_test_and_set(&ecc_busy))
        return false;
    o->config = *c;
    uint8_t private_key[32] = {0}, secret[32] = {0}, point[65] = {4U}, digest[32];
    const uECC_Curve curve = uECC_secp256r1();
    const uECC_RNG_Function previous_rng = uECC_get_rng();
    rng_owner = c;
    uECC_set_rng(random_bridge);
    bool ok =
        c->clock(c->context, &o->started_ms) &&
        uECC_valid_public_key(c->host_public + 1U, curve) == 0 &&
        uECC_make_key(point + 1U, private_key, curve) == TC_CRYPTO_SUCCESS &&
        uECC_shared_secret(c->host_public + 1U, private_key, secret, curve) == TC_CRYPTO_SUCCESS &&
        nonzero(secret, sizeof(secret));
    uECC_set_rng(previous_rng);
    rng_owner = NULL;
    atomic_flag_clear(&ecc_busy);
    if (ok) {
        memcpy(o->hello, "CPH1", 4U);
        o->hello[4] = 1U;
        memset(o->hello + 5U, 0, 3U);
        put32(o->hello + 8U, c->generation);
        memcpy(o->hello + 12U, c->s3_mac, 6U);
        memcpy(o->hello + 18U, c->u5_uid, 12U);
        memcpy(o->hello + 30U, c->binding, 32U);
        memcpy(o->hello + 62U, source, 32U);
        memcpy(o->hello + 94U, point, 65U);
        memcpy(o->hello + 223U, probe + 4U, 16U);
        ok = c->random(c->context, o->hello + 159U, 32U) == 1 && nonzero(o->hello + 159U, 32U) &&
             hash(c->host_public, 65U, o->hello + 191U) &&
             hash(o->hello, sizeof(o->hello), digest) && derive(digest, secret, o->material) &&
             c->eligible(c->context, NULL);
    }
    wipe(private_key, sizeof(private_key));
    wipe(secret, sizeof(secret));
    wipe(digest, sizeof(digest));
    if (!ok) {
        u5_pair_commission_clear(o);
        return false;
    }
    o->initialized = o->awaiting = true;
    memcpy(hello, o->hello, sizeof(o->hello));
    return true;
}
static bool current(u5_pair_commission_t *o, const u5_cota_pair_record_t *record) {
    uint32_t now_ms;
    return o->config.clock(o->config.context, &now_ms) &&
           (uint32_t)(now_ms - o->started_ms) <= U5_PAIR_TIMEOUT_MS &&
           o->config.eligible(o->config.context, record);
}
static bool record_exact(const u5_cota_pair_record_t *a, const u5_cota_pair_record_t *b) {
    return a->generation == b->generation && equal(a->pair_key, b->pair_key, 32U) &&
           equal(a->s3_mac, b->s3_mac, 6U) && equal(a->u5_uid, b->u5_uid, 12U);
}
static bool write_guard(void *context, const u5_cota_pair_record_t *record) {
    u5_pair_commission_t *o = context;
    uint8_t key_id[8];
    return o->authenticated && record == &o->record && current(o, record) &&
           u5_cota_auth_pair_key_id(record->pair_key, key_id) &&
           record->generation == o->config.generation && equal(key_id, o->config.key_id, 8U) &&
           equal(record->s3_mac, o->config.s3_mac, 6U) &&
           equal(record->u5_uid, o->config.u5_uid, 12U);
}
bool u5_pair_commission_apply(u5_pair_commission_t *o, const uint8_t command[90],
                              uint8_t result[84]) {
    if (result != NULL)
        memset(result, 0, U5_PAIR_RESULT_BYTES);
    if (o == NULL || command == NULL || result == NULL || !o->initialized || !o->awaiting)
        return false;
    o->awaiting = false;
    uint8_t raw[70] = {0};
    u5_cota_pair_record_t readback = {0};
    struct tc_aes_key_sched_struct aes;
    struct tc_ccm_mode_struct ccm;
    bool ok = memcmp(command, "CPC1", 4U) == 0 && current(o, NULL) &&
              tc_aes128_set_encrypt_key(&aes, o->material) == TC_CRYPTO_SUCCESS &&
              tc_ccm_config(&ccm, &aes, o->material + 16U, 13U, 16U) == TC_CRYPTO_SUCCESS &&
              tc_ccm_decryption_verification(raw, sizeof(raw), o->hello, sizeof(o->hello),
                                             command + 4U, 86U, &ccm) == TC_CRYPTO_SUCCESS &&
              memcmp(raw, "CPR1", 4U) == 0 && le32(raw + 66U) == crc32(raw, 66U) &&
              equal(raw + 40U, o->config.key_id, 8U);
    wipe(&aes, sizeof(aes));
    wipe(&ccm, sizeof(ccm));
    if (ok) {
        o->record.generation = le32(raw + 4U);
        memcpy(o->record.pair_key, raw + 8U, 32U);
        memcpy(o->record.s3_mac, raw + 48U, 6U);
        memcpy(o->record.u5_uid, raw + 54U, 12U);
        o->authenticated = true;
        ok = write_guard(o, &o->record);
    }
    if (ok) {
        u5_cota_pair_install_result_t status =
            o->config.install(o->config.context, &o->record, write_guard, o);
        if (status == U5_COTA_PAIR_INSTALL_PRESENT || status == U5_COTA_PAIR_INSTALL_INSTALLED) {
            if (!write_guard(o, &o->record) || !o->config.read(o->config.context, &readback) ||
                !record_exact(&o->record, &readback) || !write_guard(o, &o->record))
                status = U5_COTA_PAIR_INSTALL_UNCERTAIN;
        } else if (status != U5_COTA_PAIR_INSTALL_DISABLED &&
                   status != U5_COTA_PAIR_INSTALL_REFUSED &&
                   status != U5_COTA_PAIR_INSTALL_UNCERTAIN)
            status = U5_COTA_PAIR_INSTALL_UNCERTAIN;
        memcpy(result, "CPA1", 4U);
        result[4] = 1U;
        result[5] = (uint8_t)status;
        if (status == U5_COTA_PAIR_INSTALL_PRESENT || status == U5_COTA_PAIR_INSTALL_INSTALLED) {
            put32(result + 8U, readback.generation);
            memcpy(result + 12U, o->config.key_id, 8U);
        }
        uint8_t body[sizeof(ack_domain) + 52U];
        memcpy(body, ack_domain, sizeof(ack_domain));
        ok = hash(o->hello, sizeof(o->hello), result + 20U);
        memcpy(body + sizeof(ack_domain), result, 52U);
        ok = ok && hmac(o->material + 29U, body, sizeof(body), result + 52U);
    }
    wipe(raw, sizeof(raw));
    wipe(&readback, sizeof(readback));
    u5_pair_commission_clear(o);
    if (!ok)
        memset(result, 0, U5_PAIR_RESULT_BYTES);
    return ok;
}
