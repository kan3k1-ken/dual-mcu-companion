#include "s3_cota_decision_journal.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    uint8_t slots[2][COMPANION_S3_COTA_DECISION_RECORD_BYTES];
    uint8_t pending[COMPANION_S3_COTA_DECISION_RECORD_BYTES];
    uint8_t pending_slot;
    unsigned writes;
    unsigned syncs;
    bool authorized;
    bool fail_write;
    bool fail_sync;
    bool fail_readback;
    bool pending_valid;
} fixture_t;

static uint32_t fixture_epoch = 7U;

static void put32(uint8_t *bytes, uint32_t value) {
    for (size_t index = 0U; index < 4U; ++index) {
        bytes[index] = (uint8_t)(value >> (index * 8U));
    }
}

static void make_body(uint8_t body[COMPANION_S3_COTA_DECISION_BODY_BYTES], uint32_t transaction) {
    static const size_t hash_offsets[] = {12U, 44U, 80U, 112U, 144U, 176U, 208U};
    memset(body, 0, COMPANION_S3_COTA_DECISION_BODY_BYTES);
    memcpy(body, "CJD1", 4U);
    put32(body + 4U, transaction);
    put32(body + 8U, 8192U + 1024U);
    put32(body + 76U, fixture_epoch);
    for (size_t index = 0U; index < sizeof(hash_offsets) / sizeof(hash_offsets[0]); ++index) {
        memset(body + hash_offsets[index], (int)(index + 1U), 32U);
    }
    put32(body + 240U, 2U);
    put32(body + 244U, 3U);
    put32(body + 248U, 3U);
    put32(body + 252U, 4U);
    put32(body + 256U, 4U);
    put32(body + 260U, 5U);
}

static fixture_t empty_fixture(void) {
    fixture_t fixture = {.authorized = true};
    memset(fixture.slots, UINT8_MAX, sizeof(fixture.slots));
    return fixture;
}

static bool read_slot(const void *context, uint8_t slot, uint8_t *bytes, size_t length) {
    const fixture_t *fixture = context;
    if (fixture == NULL || slot > 1U || bytes == NULL || length != sizeof(fixture->slots[0]) ||
        (fixture->fail_readback && fixture->syncs != 0U)) {
        return false;
    }
    memcpy(bytes, fixture->slots[slot], length);
    return true;
}

static bool write_slot(void *context, uint8_t slot, const uint8_t *bytes, size_t length) {
    fixture_t *fixture = context;
    if (fixture == NULL || slot > 1U || bytes == NULL || length != sizeof(fixture->pending) ||
        fixture->pending_valid || fixture->fail_write) {
        return false;
    }
    fixture->writes++;
    fixture->pending_slot = slot;
    fixture->pending_valid = true;
    memcpy(fixture->pending, bytes, length);
    return true;
}

static bool sync_slot(void *context, uint8_t slot) {
    fixture_t *fixture = context;
    if (fixture == NULL || !fixture->pending_valid || slot != fixture->pending_slot ||
        fixture->fail_sync) {
        return false;
    }
    memcpy(fixture->slots[slot], fixture->pending, sizeof(fixture->pending));
    fixture->pending_valid = false;
    fixture->syncs++;
    return true;
}

static bool authorize(void *context, const uint8_t body[COMPANION_S3_COTA_DECISION_BODY_BYTES],
                      const companion_s3_cota_decision_snapshot_t *current) {
    const fixture_t *fixture = context;
    return fixture != NULL && fixture->authorized && body != NULL && current != NULL;
}

static companion_s3_cota_decision_backend_t backend_for(fixture_t *fixture) {
    return (companion_s3_cota_decision_backend_t){
        .context = fixture,
        .read = read_slot,
        .write = write_slot,
        .sync = sync_slot,
        .authorize = authorize,
    };
}

static void test_record_format(void) {
    uint8_t body[COMPANION_S3_COTA_DECISION_BODY_BYTES];
    uint8_t decoded[COMPANION_S3_COTA_DECISION_BODY_BYTES];
    uint8_t record[COMPANION_S3_COTA_DECISION_RECORD_BYTES];
    uint32_t generation = 0U;
    make_body(body, 42U);
    assert(companion_s3_cota_decision_body_validate(body));
    assert(!companion_s3_cota_decision_record_encode(body, 0U, record));
    assert(companion_s3_cota_decision_record_encode(body, 1U, record));
    assert(companion_s3_cota_decision_record_decode(record, decoded, &generation));
    assert(generation == 1U && memcmp(body, decoded, sizeof(body)) == 0);
    record[100] ^= 1U;
    assert(!companion_s3_cota_decision_record_decode(record, decoded, &generation));
    assert(companion_s3_cota_decision_record_encode(body, 1U, record));
    record[284] = 1U;
    assert(!companion_s3_cota_decision_record_decode(record, decoded, &generation));
    body[176] = 0U;
    memset(body + 176U, 0, 32U);
    assert(!companion_s3_cota_decision_body_validate(body));
    make_body(body, 42U);
    put32(body + 248U, 1U);
    assert(!companion_s3_cota_decision_body_validate(body));
    make_body(body, 42U);
    put32(body + 8U, 8192U + 832U * 1024U + 5U * 1024U * 1024U + 512U);
    assert(!companion_s3_cota_decision_body_validate(body));
}

static void test_save_reopen_and_monotonic_replacement(void) {
    fixture_t fixture = empty_fixture();
    companion_s3_cota_decision_backend_t backend = backend_for(&fixture);
    companion_s3_cota_decision_journal_t journal = {0};
    companion_s3_cota_decision_snapshot_t snapshot;
    uint8_t body[COMPANION_S3_COTA_DECISION_BODY_BYTES];
    make_body(body, 42U);
    assert(companion_s3_cota_decision_journal_init(&journal, &backend));
    assert(companion_s3_cota_decision_journal_load(&backend, &snapshot) && !snapshot.present);
    assert(companion_s3_cota_decision_journal_save(&journal, body));
    assert(fixture.writes == 1U && fixture.syncs == 1U);
    assert(companion_s3_cota_decision_journal_save(&journal, body));
    assert(fixture.writes == 1U);
    journal = (companion_s3_cota_decision_journal_t){0};
    assert(companion_s3_cota_decision_journal_init(&journal, &backend));
    assert(companion_s3_cota_decision_journal_load(&backend, &snapshot));
    assert(snapshot.present && snapshot.slot == 0U && snapshot.generation == 1U);
    assert(memcmp(snapshot.body, body, sizeof(body)) == 0);
    body[80] ^= 1U;
    assert(!companion_s3_cota_decision_journal_save(&journal, body));
    assert(fixture.writes == 1U);
    make_body(body, 41U);
    assert(!companion_s3_cota_decision_journal_save(&journal, body));
    make_body(body, 43U);
    fixture.authorized = false;
    assert(!companion_s3_cota_decision_journal_save(&journal, body));
    fixture.authorized = true;
    assert(companion_s3_cota_decision_journal_save(&journal, body));
    assert(companion_s3_cota_decision_journal_load(&backend, &snapshot));
    assert(snapshot.slot == 1U && snapshot.generation == 2U);
    assert(memcmp(snapshot.body, body, sizeof(body)) == 0);
}

static void test_conflicts_and_corruption(void) {
    fixture_t fixture = empty_fixture();
    companion_s3_cota_decision_backend_t backend = backend_for(&fixture);
    companion_s3_cota_decision_snapshot_t snapshot;
    uint8_t first[COMPANION_S3_COTA_DECISION_BODY_BYTES];
    uint8_t second[COMPANION_S3_COTA_DECISION_BODY_BYTES];
    make_body(first, 42U);
    make_body(second, 43U);
    assert(companion_s3_cota_decision_record_encode(first, 7U, fixture.slots[0]));
    assert(companion_s3_cota_decision_record_encode(second, 7U, fixture.slots[1]));
    assert(!companion_s3_cota_decision_journal_load(&backend, &snapshot));
    assert(companion_s3_cota_decision_record_encode(second, 8U, fixture.slots[1]));
    assert(companion_s3_cota_decision_journal_load(&backend, &snapshot));
    assert(snapshot.slot == 1U && snapshot.generation == 8U);
    fixture.slots[1][100] ^= 1U;
    assert(companion_s3_cota_decision_journal_load(&backend, &snapshot));
    assert(snapshot.slot == 0U && snapshot.generation == 7U);
    fixture.slots[0][100] ^= 1U;
    assert(!companion_s3_cota_decision_journal_load(&backend, &snapshot));
    assert(companion_s3_cota_decision_record_encode(first, 1U, fixture.slots[0]));
    assert(
        companion_s3_cota_decision_record_encode(second, UINT32_C(0x80000001), fixture.slots[1]));
    assert(!companion_s3_cota_decision_journal_load(&backend, &snapshot));
}

static void test_fault_latch_and_recovery(void) {
    uint8_t body[COMPANION_S3_COTA_DECISION_BODY_BYTES];
    make_body(body, 42U);
    for (unsigned failure = 0U; failure < 3U; ++failure) {
        fixture_t fixture = empty_fixture();
        companion_s3_cota_decision_backend_t backend = backend_for(&fixture);
        companion_s3_cota_decision_journal_t journal = {0};
        companion_s3_cota_decision_snapshot_t snapshot;
        assert(companion_s3_cota_decision_journal_init(&journal, &backend));
        fixture.fail_write = failure == 0U;
        fixture.fail_sync = failure == 1U;
        fixture.fail_readback = failure == 2U;
        assert(!companion_s3_cota_decision_journal_save(&journal, body));
        assert(journal.faulted);
        fixture.fail_write = fixture.fail_sync = fixture.fail_readback = false;
        assert(!companion_s3_cota_decision_journal_save(&journal, body));
        journal = (companion_s3_cota_decision_journal_t){0};
        assert(companion_s3_cota_decision_journal_init(&journal, &backend));
        assert(companion_s3_cota_decision_journal_load(&backend, &snapshot));
        if (failure == 2U) {
            assert(snapshot.present && memcmp(snapshot.body, body, sizeof(body)) == 0);
        } else {
            assert(!snapshot.present);
        }
    }
}

int main(void) {
    const uint32_t epochs[] = {7U, 0U};
    for (unsigned index = 0U; index < 2U; ++index) {
        fixture_epoch = epochs[index];
        test_record_format();
        test_save_reopen_and_monotonic_replacement();
        test_conflicts_and_corruption();
        test_fault_latch_and_recovery();
    }
    puts("S3 CJD1 decision journal: format, durability, failure and recovery PASS");
    return 0;
}
