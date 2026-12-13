#include "u5_cota_pair_commission.h"
#include "u5_cota_pair_auth.h"
#include <assert.h>
#include <string.h>
#include <tinycrypt/ecc.h>

static u5_pair_commission_t owner;
static u5_pair_commission_config_t config;
static u5_cota_pair_record_t copies[2];
static bool present[2];
static uint32_t clock_ms;
static unsigned effects, failure, checks, revoke_at;

/* Windows vendor header advertises an OS RNG supplied by its platform port.
 * Deliberately unusable fallback: the production owner must install its RNG. */
int default_CSPRNG(uint8_t *out, unsigned bytes) {
    (void)out;
    (void)bytes;
    return 0;
}

static bool eligible(void *context, const u5_cota_pair_record_t *record) {
    (void)context;
    (void)record;
    ++checks;
    return failure != 1U && (revoke_at == 0U || checks < revoke_at);
}
static bool clock_now(void *context, uint32_t *now) {
    (void)context;
    *now = clock_ms;
    return failure != 2U;
}
static int random_bytes(void *context, uint8_t *out, size_t bytes) {
    (void)context;
    memset(out, failure == 4U ? 0 : 0x31, bytes);
    return failure != 3U;
}
static bool same(const u5_cota_pair_record_t *a, const u5_cota_pair_record_t *b) {
    return a->generation == b->generation && memcmp(a->pair_key, b->pair_key, 32U) == 0 &&
           memcmp(a->s3_mac, b->s3_mac, 6U) == 0 && memcmp(a->u5_uid, b->u5_uid, 12U) == 0;
}
static u5_cota_pair_install_result_t install(void *context, const u5_cota_pair_record_t *record,
                                             u5_cota_pair_install_guard_fn guard, void *guard_ctx) {
    (void)context;
    uint8_t id[8];
    assert(u5_cota_auth_pair_key_id(record->pair_key, id));
    if (failure == 5U)
        return U5_COTA_PAIR_INSTALL_REFUSED;
    for (unsigned i = 0U; i < 2U; ++i)
        if (present[i] && !same(&copies[i], record))
            return U5_COTA_PAIR_INSTALL_REFUSED;
    const bool already = present[0] && present[1];
    for (unsigned i = 0U; i < 2U; ++i) {
        if (!guard(guard_ctx, record))
            return U5_COTA_PAIR_INSTALL_UNCERTAIN;
        if (!present[i]) {
            copies[i] = *record;
            present[i] = true;
            ++effects;
        }
        if (failure == 6U)
            return U5_COTA_PAIR_INSTALL_UNCERTAIN;
    }
    if (failure == 7U)
        clock_ms += 6000U;
    return already ? U5_COTA_PAIR_INSTALL_PRESENT : U5_COTA_PAIR_INSTALL_INSTALLED;
}
static bool read_pair(void *context, u5_cota_pair_record_t *record) {
    (void)context;
    if (failure == 8U || !present[0] || !present[1] || !same(&copies[0], &copies[1]))
        return false;
    *record = copies[0];
    if (failure == 9U)
        record->pair_key[0] ^= 1U;
    return true;
}
void pc_reset(void) {
    u5_pair_commission_clear(&owner);
    memset(&config, 0, sizeof(config));
    memset(copies, 0, sizeof(copies));
    memset(present, 0, sizeof(present));
    clock_ms = 1000U;
    effects = failure = checks = revoke_at = 0U;
}
void pc_fault(unsigned code, unsigned value) {
    if (code == 10U)
        revoke_at = value;
    else
        failure = code;
}
void pc_now(uint32_t now) { clock_ms = now; }
unsigned pc_effects(void) { return effects; }
unsigned pc_checks(void) { return checks; }
unsigned pc_cleared(void) {
    const uint8_t *p = (const uint8_t *)&owner;
    uint8_t any = 0U;
    for (size_t i = 0U; i < sizeof(owner); ++i)
        any |= p[i];
    return any == 0U;
}
int pc_begin(const uint8_t public_config[127], const uint8_t source[32], const uint8_t probe[24],
             uint8_t hello[239]) {
    config.generation = (uint32_t)public_config[0] | (uint32_t)public_config[1] << 8U |
                        (uint32_t)public_config[2] << 16U | (uint32_t)public_config[3] << 24U;
    memcpy(config.key_id, public_config + 4U, 8U);
    memcpy(config.s3_mac, public_config + 12U, 6U);
    memcpy(config.u5_uid, public_config + 18U, 12U);
    memcpy(config.host_public, public_config + 30U, 65U);
    memcpy(config.binding, public_config + 95U, 32U);
    config.eligible = eligible;
    config.random = random_bytes;
    config.clock = clock_now;
    config.install = install;
    config.read = read_pair;
    const uECC_RNG_Function previous = uECC_get_rng();
    const bool ok = u5_pair_commission_begin(&owner, &config, source, probe, hello);
    assert(uECC_get_rng() == previous);
    return ok;
}
int pc_apply(const uint8_t *command, size_t bytes, uint8_t result[84]) {
    if (bytes != U5_PAIR_COMMAND_BYTES) {
        u5_pair_commission_clear(&owner);
        memset(result, 0, 84U);
        return false;
    }
    return u5_pair_commission_apply(&owner, command, result);
}
