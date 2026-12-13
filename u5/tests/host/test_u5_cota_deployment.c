#include "u5_cota_deployment.h"
#include "cota_deployment_fixture.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static unsigned signature_calls;
bool deployment_real_verify(const uint8_t *key, size_t key_bytes, const uint8_t *digest,
                            size_t digest_bytes, const uint8_t *signature, size_t signature_bytes);
bool companion_u5_cota_verify_es256(const uint8_t *key, size_t key_bytes, const uint8_t *digest,
                                    size_t digest_bytes, const uint8_t *signature,
                                    size_t signature_bytes) {
    ++signature_calls;
    return deployment_real_verify(key, key_bytes, digest, digest_bytes, signature, signature_bytes);
}

typedef struct {
    uint8_t record[2][288];
    uint8_t key[65];
    companion_u5_cota_deployment_facts_t facts;
    unsigned reads;
    unsigned fail_at;
    unsigned revoke_at;
    unsigned change_uid_at;
} fixture_t;

static bool read_boundary(fixture_t *fixture) {
    ++fixture->reads;
    if (fixture->reads == fixture->revoke_at) {
        fixture->facts.release_protected = false;
    }
    if (fixture->reads == fixture->change_uid_at) {
        fixture->facts.uid[0] ^= 1U;
    }
    return fixture->reads != fixture->fail_at;
}

static bool facts_read(void *context, companion_u5_cota_deployment_facts_t *facts) {
    fixture_t *fixture = context;
    if (!read_boundary(fixture)) {
        return false;
    }
    *facts = fixture->facts;
    return true;
}

static bool witness_read(void *context, uint8_t slot, uint8_t record[288]) {
    fixture_t *fixture = context;
    if (!read_boundary(fixture) || slot >= 2U) {
        return false;
    }
    memcpy(record, fixture->record[slot], 288U);
    return true;
}

static bool key_read(void *context, uint8_t key[65]) {
    fixture_t *fixture = context;
    if (!read_boundary(fixture)) {
        return false;
    }
    memcpy(key, fixture->key, 65U);
    return true;
}

static companion_u5_cota_deployment_config_t initialize(fixture_t *fixture) {
    memset(fixture, 0, sizeof(*fixture));
    memcpy(fixture->record[0], fixture_witness, 288U);
    memcpy(fixture->record[1], fixture_witness, 288U);
    memcpy(fixture->key, fixture_key, 65U);
    memcpy(fixture->facts.uid, fixture_witness + 16U, 12U);
    memcpy(fixture->facts.boot_root, fixture_witness + 72U, 32U);
    fixture->facts.release_protected = true;
    companion_u5_cota_deployment_config_t config = {.context = fixture,
                                                    .read_facts = facts_read,
                                                    .read_witness = witness_read,
                                                    .read_key = key_read};
    memcpy(config.cota_root, fixture_witness + 104U, 32U);
    memcpy(config.u5_root, fixture_witness + 72U, 32U);
    memcpy(config.s3_root, fixture_witness + 40U, 32U);
    return config;
}

static void refused(companion_u5_cota_deployment_t *provider) {
    bool physical = true;
    bool security = true;
    unsigned before = signature_calls;
    assert(!companion_u5_cota_deployment_read(provider, 37U, UINT32_MAX, &physical, &security));
    assert(!physical && !security && signature_calls == before);
}

int main(void) {
    fixture_t fixture;
    companion_u5_cota_deployment_t provider;
    companion_u5_cota_deployment_config_t config = initialize(&fixture);
    unsigned before = signature_calls;
    assert(companion_u5_cota_deployment_init(&provider, &config));
    assert(signature_calls == before + 1U);
    unsigned startup_reads = fixture.reads;
    fixture.reads = 0U;
    bool physical = false;
    bool security = false;
    assert(companion_u5_cota_deployment_read(&provider, 37U, UINT32_MAX, &physical, &security));
    assert(physical && security && signature_calls == before + 1U);
    unsigned live_reads = fixture.reads;

    for (size_t byte = 0U; byte < 288U; ++byte) {
        config = initialize(&fixture);
        fixture.record[0][byte] ^= 1U;
        fixture.record[1][byte] ^= 1U;
        assert(!companion_u5_cota_deployment_init(&provider, &config));
        refused(&provider);
    }
    for (size_t slot = 0U; slot < 2U; ++slot) {
        for (size_t byte = 0U; byte < 288U; ++byte) {
            config = initialize(&fixture);
            assert(companion_u5_cota_deployment_init(&provider, &config));
            fixture.record[slot][byte] ^= 1U;
            refused(&provider);
        }
    }
    for (size_t byte = 0U; byte < 288U; ++byte) {
        config = initialize(&fixture);
        assert(companion_u5_cota_deployment_init(&provider, &config));
        fixture.record[0][byte] ^= 1U;
        fixture.record[1][byte] ^= 1U;
        refused(&provider);
    }
    for (unsigned point = 1U; point <= startup_reads; ++point) {
        for (unsigned kind = 0U; kind < 3U; ++kind) {
            config = initialize(&fixture);
            if (kind == 0U)
                fixture.fail_at = point;
            if (kind == 1U)
                fixture.revoke_at = point;
            if (kind == 2U)
                fixture.change_uid_at = point;
            assert(!companion_u5_cota_deployment_init(&provider, &config));
            refused(&provider);
        }
    }
    for (unsigned point = 1U; point <= live_reads; ++point) {
        for (unsigned kind = 0U; kind < 3U; ++kind) {
            config = initialize(&fixture);
            assert(companion_u5_cota_deployment_init(&provider, &config));
            fixture.reads = 0U;
            if (kind == 0U)
                fixture.fail_at = point;
            if (kind == 1U)
                fixture.revoke_at = point;
            if (kind == 2U)
                fixture.change_uid_at = point;
            refused(&provider);
        }
    }
    for (size_t byte = 0U; byte < 65U; ++byte) {
        config = initialize(&fixture);
        assert(companion_u5_cota_deployment_init(&provider, &config));
        fixture.key[byte] ^= 1U;
        refused(&provider);
        assert(!companion_u5_cota_deployment_init(&provider, &config));
    }
    for (size_t byte = 0U; byte < 44U; ++byte) {
        config = initialize(&fixture);
        assert(companion_u5_cota_deployment_init(&provider, &config));
        if (byte < 12U)
            fixture.facts.uid[byte] ^= 1U;
        else
            fixture.facts.boot_root[byte - 12U] ^= 1U;
        refused(&provider);
        assert(!companion_u5_cota_deployment_init(&provider, &config));
    }
    for (size_t byte = 0U; byte < 32U; ++byte) {
        config = initialize(&fixture);
        config.cota_root[byte] ^= 1U;
        assert(!companion_u5_cota_deployment_init(&provider, &config));
        config = initialize(&fixture);
        config.u5_root[byte] ^= 1U;
        assert(!companion_u5_cota_deployment_init(&provider, &config));
        config = initialize(&fixture);
        config.s3_root[byte] ^= 1U;
        assert(!companion_u5_cota_deployment_init(&provider, &config));
    }
    config = initialize(&fixture);
    memset(fixture.record, 0, sizeof(fixture.record));
    assert(!companion_u5_cota_deployment_init(&provider, &config));
    refused(&provider);
    config = initialize(&fixture);
    memset(fixture.record, 0xff, sizeof(fixture.record));
    assert(!companion_u5_cota_deployment_init(&provider, &config));
    config = initialize(&fixture);
    assert(companion_u5_cota_deployment_init(&provider, &config));
    physical = true;
    security = true;
    assert(!companion_u5_cota_deployment_read(&provider, 0U, 0U, &physical, &security));
    assert(!physical && !security);
    physical = true;
    assert(!companion_u5_cota_deployment_read(&provider, 1U, 0U, &physical, NULL));
    assert(!physical);
    security = true;
    assert(!companion_u5_cota_deployment_read(NULL, 1U, 0U, NULL, &security));
    assert(!security);
    assert(!companion_u5_cota_deployment_init(&provider, NULL));
    refused(&provider);
    printf("PASS U5 deployment real TinyCrypt: 288 startup + 864 live byte faults, "
           "65 key + 44 native identity + 96 root faults; %u startup/%u live read boundaries "
           "each failed/revoked/identity-changed; live verification calls=0\n",
           startup_reads, live_reads);
    return 0;
}
