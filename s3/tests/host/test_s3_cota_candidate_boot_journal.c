#include "s3_cota_candidate_boot_journal.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    uint8_t slots[2][COMPANION_S3_COTA_CANDIDATE_BOOT_RECORD_BYTES];
    uint8_t pending[COMPANION_S3_COTA_CANDIDATE_BOOT_RECORD_BYTES];
    uint8_t pending_slot;
    unsigned writes;
    unsigned syncs;
    bool pending_valid;
    bool fail_write;
    bool fail_sync;
    bool fail_readback;
    bool torn_commit;
} fixture_t;

static fixture_t empty_fixture(void) {
    fixture_t fixture = {0};
    memset(fixture.slots, UINT8_MAX, sizeof(fixture.slots));
    return fixture;
}

static companion_s3_cota_candidate_boot_identity_t
identity(uint32_t transaction, uint8_t package_byte, uint8_t image_byte) {
    companion_s3_cota_candidate_boot_identity_t result = {.transaction_id = transaction};
    memset(result.package_sha256, package_byte, sizeof(result.package_sha256));
    memset(result.image_sha256, image_byte, sizeof(result.image_sha256));
    return result;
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
    fixture->pending_valid = true;
    fixture->pending_slot = slot;
    memcpy(fixture->pending, bytes, length);
    return true;
}

static bool sync_slot(void *context, uint8_t slot) {
    fixture_t *fixture = context;
    if (fixture == NULL || !fixture->pending_valid || slot != fixture->pending_slot ||
        fixture->fail_sync) {
        return false;
    }
    memcpy(fixture->slots[slot], fixture->pending,
           fixture->torn_commit ? 20U : sizeof(fixture->pending));
    fixture->pending_valid = false;
    fixture->syncs++;
    return true;
}

static companion_s3_cota_candidate_boot_backend_t backend_for(fixture_t *fixture) {
    return (companion_s3_cota_candidate_boot_backend_t){
        .context = fixture,
        .read = read_slot,
        .write = write_slot,
        .sync = sync_slot,
    };
}

static void test_format_and_corruption(void) {
    companion_s3_cota_candidate_boot_record_t record = {.identity = identity(42U, 1U, 2U),
                                                        .attempts = 1U};
    companion_s3_cota_candidate_boot_record_t decoded;
    uint8_t bytes[COMPANION_S3_COTA_CANDIDATE_BOOT_RECORD_BYTES];
    uint32_t generation;
    assert(companion_s3_cota_candidate_boot_record_encode(&record, 1U, bytes));
    assert(companion_s3_cota_candidate_boot_record_decode(bytes, &decoded, &generation));
    assert(generation == 1U && decoded.attempts == 1U && decoded.identity.transaction_id == 42U);
    bytes[6] = 1U;
    assert(!companion_s3_cota_candidate_boot_record_decode(bytes, &decoded, &generation));
    assert(companion_s3_cota_candidate_boot_record_encode(&record, 1U, bytes));
    bytes[48] ^= 1U;
    assert(!companion_s3_cota_candidate_boot_record_decode(bytes, &decoded, &generation));
    record.attempts = 0U;
    assert(!companion_s3_cota_candidate_boot_record_encode(&record, 1U, bytes));
    record.attempts = 4U;
    assert(!companion_s3_cota_candidate_boot_record_encode(&record, 1U, bytes));
    record.attempts = 1U;
    memset(record.identity.image_sha256, 0, sizeof(record.identity.image_sha256));
    assert(!companion_s3_cota_candidate_boot_record_encode(&record, 1U, bytes));
}

static void test_boot_limit_and_new_transaction(void) {
    fixture_t fixture = empty_fixture();
    companion_s3_cota_candidate_boot_backend_t backend = backend_for(&fixture);
    companion_s3_cota_candidate_boot_journal_t journal = {0};
    companion_s3_cota_candidate_boot_identity_t first = identity(42U, 1U, 2U);
    companion_s3_cota_candidate_boot_identity_t next = identity(43U, 3U, 4U);
    companion_s3_cota_candidate_boot_snapshot_t snapshot;
    uint8_t attempts = 0U;
    assert(companion_s3_cota_candidate_boot_journal_init(&journal, &backend));
    assert(companion_s3_cota_candidate_boot_journal_record(&journal, &first, &attempts));
    assert(attempts == 1U && fixture.writes == 1U && fixture.syncs == 1U);
    for (uint8_t expected = 2U; expected <= 3U; ++expected) {
        journal = (companion_s3_cota_candidate_boot_journal_t){0};
        assert(companion_s3_cota_candidate_boot_journal_init(&journal, &backend));
        assert(companion_s3_cota_candidate_boot_journal_record(&journal, &first, &attempts));
        assert(attempts == expected);
    }
    journal = (companion_s3_cota_candidate_boot_journal_t){0};
    assert(companion_s3_cota_candidate_boot_journal_init(&journal, &backend));
    assert(!companion_s3_cota_candidate_boot_journal_record(&journal, &first, &attempts));
    assert(journal.faulted && fixture.writes == 3U);
    assert(!companion_s3_cota_candidate_boot_journal_record(&journal, &next, &attempts));
    journal = (companion_s3_cota_candidate_boot_journal_t){0};
    assert(companion_s3_cota_candidate_boot_journal_init(&journal, &backend));
    assert(companion_s3_cota_candidate_boot_journal_record(&journal, &next, &attempts));
    assert(attempts == 1U);
    assert(companion_s3_cota_candidate_boot_journal_load(&backend, &snapshot));
    assert(snapshot.present && snapshot.generation == 4U &&
           snapshot.record.identity.transaction_id == 43U);
}

static void test_identity_and_history_fail_closed(void) {
    fixture_t fixture = empty_fixture();
    companion_s3_cota_candidate_boot_backend_t backend = backend_for(&fixture);
    companion_s3_cota_candidate_boot_journal_t journal = {0};
    companion_s3_cota_candidate_boot_identity_t first = identity(42U, 1U, 2U);
    companion_s3_cota_candidate_boot_identity_t wrong = identity(42U, 1U, 3U);
    companion_s3_cota_candidate_boot_identity_t wrong_package = identity(42U, 3U, 2U);
    companion_s3_cota_candidate_boot_identity_t older = identity(41U, 1U, 2U);
    companion_s3_cota_candidate_boot_record_t bad = {.identity = first, .attempts = 3U};
    companion_s3_cota_candidate_boot_snapshot_t snapshot;
    uint8_t attempts = 0U;
    assert(companion_s3_cota_candidate_boot_journal_init(&journal, &backend));
    assert(companion_s3_cota_candidate_boot_journal_record(&journal, &first, &attempts));
    journal = (companion_s3_cota_candidate_boot_journal_t){0};
    assert(companion_s3_cota_candidate_boot_journal_init(&journal, &backend));
    assert(!companion_s3_cota_candidate_boot_journal_record(&journal, &wrong, &attempts));
    assert(!companion_s3_cota_candidate_boot_journal_record(&journal, &wrong_package, &attempts));
    assert(!companion_s3_cota_candidate_boot_journal_record(&journal, &older, &attempts));
    assert(fixture.writes == 1U);
    assert(companion_s3_cota_candidate_boot_record_encode(&bad, 2U, fixture.slots[1]));
    assert(!companion_s3_cota_candidate_boot_journal_load(&backend, &snapshot));
    memset(fixture.slots[1], UINT8_MAX, sizeof(fixture.slots[1]));
    fixture.slots[0][20] ^= 1U;
    assert(!companion_s3_cota_candidate_boot_journal_load(&backend, &snapshot));
    assert(companion_s3_cota_candidate_boot_record_encode(&bad, 2U, fixture.slots[1]));
    memset(fixture.slots[0], UINT8_MAX, sizeof(fixture.slots[0]));
    assert(!companion_s3_cota_candidate_boot_journal_load(&backend, &snapshot));
    bad.attempts = 1U;
    assert(companion_s3_cota_candidate_boot_record_encode(&bad, 1U, fixture.slots[1]));
    assert(!companion_s3_cota_candidate_boot_journal_load(&backend, &snapshot));
}

static void test_write_fault_latches_and_reboot_reconciles(void) {
    companion_s3_cota_candidate_boot_identity_t first = identity(42U, 1U, 2U);
    for (unsigned failure = 0U; failure < 4U; ++failure) {
        fixture_t fixture = empty_fixture();
        companion_s3_cota_candidate_boot_backend_t backend = backend_for(&fixture);
        companion_s3_cota_candidate_boot_journal_t journal = {0};
        companion_s3_cota_candidate_boot_snapshot_t snapshot;
        uint8_t attempts = 0U;
        assert(companion_s3_cota_candidate_boot_journal_init(&journal, &backend));
        fixture.fail_write = failure == 0U;
        fixture.fail_sync = failure == 1U;
        fixture.fail_readback = failure == 2U;
        fixture.torn_commit = failure == 3U;
        assert(!companion_s3_cota_candidate_boot_journal_record(&journal, &first, &attempts));
        assert(journal.faulted && attempts == 0U);
        fixture.fail_write = fixture.fail_sync = fixture.fail_readback = false;
        fixture.torn_commit = false;
        assert(!companion_s3_cota_candidate_boot_journal_record(&journal, &first, &attempts));
        fixture.pending_valid = false;
        journal = (companion_s3_cota_candidate_boot_journal_t){0};
        if (failure == 3U) {
            assert(!companion_s3_cota_candidate_boot_journal_init(&journal, &backend));
        } else {
            assert(companion_s3_cota_candidate_boot_journal_init(&journal, &backend));
            assert(companion_s3_cota_candidate_boot_journal_load(&backend, &snapshot));
            assert(snapshot.present == (failure == 2U));
        }
    }
}

int main(void) {
    test_format_and_corruption();
    test_boot_limit_and_new_transaction();
    test_identity_and_history_fail_closed();
    test_write_fault_latches_and_reboot_reconciles();
    puts("S3 COTA candidate boot journal: identity, limit, corruption and faults PASS");
    return 0;
}
