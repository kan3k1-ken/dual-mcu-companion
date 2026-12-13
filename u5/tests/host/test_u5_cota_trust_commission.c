#include "u5_cota_trust_commission.h"
#include "u5_ota_partitions.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <tinycrypt/constants.h>
#include <tinycrypt/sha256.h>

static uint8_t flash_bytes[COMPANION_U5_OTA_FLASH_BYTES];
static uint8_t preserved[COMPANION_U5_OTA_FLASH_BYTES];
typedef struct {
    companion_u5_cota_trust_snapshot_t initial;
    unsigned writes, auth_calls, ready_calls, guard_calls;
    bool authenticated, ready, allowed, fail_read, fail_program, corrupt_program, fail_readback;
    unsigned auth_fail_at, ready_fail_at, guard_fail_at;
    size_t partial;
} fixture_t;

static bool auth(void *context, companion_u5_cota_trust_snapshot_t *initial) {
    fixture_t *f = context;
    ++f->auth_calls;
    if (!f->authenticated || f->auth_calls == f->auth_fail_at)
        return false;
    *initial = f->initial;
    return true;
}
static bool ready(void *context) {
    fixture_t *f = context;
    ++f->ready_calls;
    return f->ready && f->ready_calls != f->ready_fail_at;
}
static bool allowed(void *context) {
    fixture_t *f = context;
    ++f->guard_calls;
    return f->allowed && f->guard_calls != f->guard_fail_at;
}
static bool read_flash(void *context, uint32_t address, uint8_t *bytes, size_t count) {
    fixture_t *f = context;
    assert(address >= COMPANION_U5_OTA_FLASH_START && address <= COMPANION_U5_OTA_FLASH_END);
    assert(count <= COMPANION_U5_OTA_FLASH_END - address);
    if (f->fail_read || (f->writes && f->fail_readback))
        return false;
    memcpy(bytes, flash_bytes + address - COMPANION_U5_OTA_FLASH_START, count);
    return true;
}
static bool program(void *context, uint32_t address, const uint8_t *bytes, size_t count) {
    fixture_t *f = context;
    assert(address == COMPANION_U5_OTA_TRUST_SLOT0_START);
    assert(count == COMPANION_U5_COTA_TRUST_RECORD_BYTES);
    assert((uintptr_t)bytes % COMPANION_U5_OTA_FLASH_PROGRAM_BYTES == 0U);
    ++f->writes;
    if (f->fail_program)
        return false;
    size_t actual = f->partial ? f->partial : count;
    uint8_t *destination = flash_bytes + address - COMPANION_U5_OTA_FLASH_START;
    for (size_t i = 0; i < actual; ++i) {
        assert(destination[i] == UINT8_MAX);
        destination[i] = bytes[i];
    }
    if (f->corrupt_program)
        destination[20] ^= 1;
    return !f->partial;
}
static void init(fixture_t *f) {
    memset(f, 0, sizeof(*f));
    memset(flash_bytes, 0xff, sizeof(flash_bytes));
    /* Real valid P256 point, and non-target user-data sentinel. */
    static const uint8_t point[65] = {
        0x04, 0x6b, 0x17, 0xd1, 0xf2, 0xe1, 0x2c, 0x42, 0x47, 0xf8, 0xbc, 0xe6, 0xe5,
        0x63, 0xa4, 0x40, 0xf2, 0x77, 0x03, 0x7d, 0x81, 0x2d, 0xeb, 0x33, 0xa0, 0xf4,
        0xa1, 0x39, 0x45, 0xd8, 0x98, 0xc2, 0x96, 0x4f, 0xe3, 0x42, 0xe2, 0xfe, 0x1a,
        0x7f, 0x9b, 0x8e, 0xe7, 0xeb, 0x4a, 0x7c, 0x0f, 0x9e, 0x16, 0x2b, 0xce, 0x33,
        0x57, 0x6b, 0x31, 0x5e, 0xce, 0xcb, 0xb6, 0x40, 0x68, 0x37, 0xbf, 0x51, 0xf5};
    memcpy(f->initial.environment, "release", sizeof("release"));
    f->initial.keys[0].enabled = true;
    f->initial.keys[0].id_bytes = 32;
    memcpy(f->initial.keys[0].public_key, point, sizeof(point));
    struct tc_sha256_state_struct sha;
    assert(tc_sha256_init(&sha) == TC_CRYPTO_SUCCESS);
    assert(tc_sha256_update(&sha, point, sizeof(point)) == TC_CRYPTO_SUCCESS);
    assert(tc_sha256_final(f->initial.keys[0].id, &sha) == TC_CRYPTO_SUCCESS);
    f->authenticated = f->ready = f->allowed = true;
    flash_bytes[0x1d0010] = 0x5a;
    flash_bytes[0x1fc010] = 0xa5;
    memcpy(preserved, flash_bytes, sizeof(preserved));
}
static companion_u5_cota_trust_commission_result_t run(fixture_t *f) {
    const companion_u5_cota_trust_commission_config_t c = {.context = f,
                                                           .authenticate = auth,
                                                           .source_ready = ready,
                                                           .effect_allowed = allowed,
                                                           .read = read_flash,
                                                           .program = program};
    return companion_u5_cota_trust_commission(&c);
}
static void refusal(fixture_t *f) {
    assert(run(f) == COMPANION_U5_COTA_TRUST_COMMISSION_REFUSED);
    assert(f->writes == 0);
    assert(memcmp(flash_bytes, preserved, sizeof(preserved)) == 0);
}
int main(void) {
    fixture_t f;
    init(&f);
    assert(run(&f) == COMPANION_U5_COTA_TRUST_COMMISSION_PROGRAMMED && f.writes == 1);
    uint32_t offset = COMPANION_U5_OTA_TRUST_SLOT0_START - COMPANION_U5_OTA_FLASH_START;
    uint8_t expected[544];
    assert(companion_u5_cota_trust_record_encode(&f.initial, 1, expected, sizeof(expected)));
    assert(memcmp(flash_bytes + offset, expected, sizeof(expected)) == 0);
    assert(memcmp(flash_bytes, preserved, offset) == 0);
    assert(memcmp(flash_bytes + offset + 544, preserved + offset + 544,
                  sizeof(preserved) - offset - 544) == 0);
    f.authenticated = false;
    f.ready = false;
    f.allowed = false;
    assert(run(&f) == COMPANION_U5_COTA_TRUST_COMMISSION_PRESENT && f.writes == 1);
    /* A rotated valid policy survives future boots without seeding epoch 0. */
    f.initial.epoch = 3;
    assert(
        companion_u5_cota_trust_record_encode(&f.initial, 4, flash_bytes + offset + 0x2000, 544));
    assert(run(&f) == COMPANION_U5_COTA_TRUST_COMMISSION_PRESENT && f.writes == 1);
    init(&f);
    f.authenticated = false;
    refusal(&f);
    init(&f);
    f.ready = false;
    refusal(&f);
    init(&f);
    f.allowed = false;
    refusal(&f);
    init(&f);
    f.fail_read = true;
    refusal(&f);
    init(&f);
    f.auth_fail_at = 2;
    refusal(&f);
    init(&f);
    f.ready_fail_at = 2;
    refusal(&f);
    init(&f);
    f.guard_fail_at = 2;
    refusal(&f);
    init(&f);
    f.guard_fail_at = 3;
    refusal(&f);
    init(&f);
    memcpy(f.initial.environment, "development", 12);
    refusal(&f);
    init(&f);
    f.initial.epoch = 1;
    refusal(&f);
    const uint32_t pages[] = {0x1d8000, 0x1da000, 0x1dc000, 0x1de000};
    for (size_t p = 0; p < 4; ++p)
        for (size_t pos = 0; pos < 3; ++pos) {
            init(&f);
            size_t at = pages[p] + (pos == 0 ? 0 : pos == 1 ? 544 : 8191);
            flash_bytes[at] = 0;
            memcpy(preserved, flash_bytes, sizeof(preserved));
            refusal(&f);
        }
    for (size_t p = 0; p < 6; ++p) {
        init(&f);
        flash_bytes[0x1f0000 + p * 8192 + 8191] = 0;
        memcpy(preserved, flash_bytes, sizeof(preserved));
        refusal(&f);
    }
    init(&f);
    f.fail_program = true;
    assert(run(&f) == COMPANION_U5_COTA_TRUST_COMMISSION_REFUSED && f.writes == 1);
    init(&f);
    f.corrupt_program = true;
    assert(run(&f) == COMPANION_U5_COTA_TRUST_COMMISSION_REFUSED && f.writes == 1);
    f.corrupt_program = false;
    assert(run(&f) == COMPANION_U5_COTA_TRUST_COMMISSION_REFUSED && f.writes == 1);
    init(&f);
    f.fail_readback = true;
    assert(run(&f) == COMPANION_U5_COTA_TRUST_COMMISSION_REFUSED && f.writes == 1);
    for (size_t partial = 16; partial < 544; partial += 16) {
        init(&f);
        f.partial = partial;
        assert(run(&f) == COMPANION_U5_COTA_TRUST_COMMISSION_REFUSED && f.writes == 1);
        f.partial = 0;
        assert(run(&f) == COMPANION_U5_COTA_TRUST_COMMISSION_REFUSED && f.writes == 1);
    }
    assert(companion_u5_cota_trust_commission(NULL) == COMPANION_U5_COTA_TRUST_COMMISSION_REFUSED);
    puts("PASS first-Trust: exact544 "
         "program-only,preservation,idempotence,rotation,authority/read/state/effect "
         "negatives,full-page/journal residue,corrupt readback and all33 partial quadword "
         "boundaries");
    return 0;
}
