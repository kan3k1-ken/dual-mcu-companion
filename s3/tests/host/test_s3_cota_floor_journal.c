#include "s3_cota_floor_journal.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                                \
            ++failures;                                                                            \
        }                                                                                          \
    } while (0)

typedef struct {
    uint8_t durable[2][COMPANION_S3_COTA_FLOOR_RECORD_BYTES];
    uint8_t pending[COMPANION_S3_COTA_FLOOR_RECORD_BYTES];
    uint8_t pending_slot;
    bool has_pending;
    bool fail_write;
    uint8_t fail_sync_mode;
    unsigned reads;
    unsigned writes;
    unsigned syncs;
    unsigned corrupt_read_on;
} memory_t;

typedef struct {
    bool allowed;
    unsigned calls;
    unsigned reject_on;
} authorization_t;

static bool read_slot(const void *context, uint8_t slot, uint8_t *bytes, size_t length) {
    memory_t *memory = (memory_t *)context;
    if (memory == NULL || slot > 1U || bytes == NULL ||
        length != COMPANION_S3_COTA_FLOOR_RECORD_BYTES) {
        return false;
    }
    memcpy(bytes, memory->durable[slot], length);
    ++memory->reads;
    if (memory->reads == memory->corrupt_read_on) {
        bytes[24] ^= 1U;
    }
    return true;
}

static bool write_slot(void *context, uint8_t slot, const uint8_t *bytes, size_t length) {
    memory_t *memory = context;
    if (memory == NULL || slot > 1U || bytes == NULL || memory->has_pending ||
        length != COMPANION_S3_COTA_FLOOR_RECORD_BYTES) {
        return false;
    }
    ++memory->writes;
    if (memory->fail_write) {
        return false;
    }
    memcpy(memory->pending, bytes, length);
    memory->pending_slot = slot;
    memory->has_pending = true;
    return true;
}

static bool sync_slot(void *context, uint8_t slot) {
    memory_t *memory = context;
    if (memory == NULL || !memory->has_pending || memory->pending_slot != slot) {
        return false;
    }
    ++memory->syncs;
    if (memory->fail_sync_mode == 1U) {
        return false;
    }
    memcpy(memory->durable[slot], memory->pending, sizeof(memory->pending));
    memory->has_pending = false;
    return memory->fail_sync_mode != 2U;
}

static bool authorize(void *context, const companion_s3_cota_floor_record_t *current,
                      const companion_s3_cota_floor_record_t *next) {
    authorization_t *authorization = context;
    if (authorization == NULL || current == NULL || next == NULL) {
        return false;
    }
    ++authorization->calls;
    return authorization->allowed && authorization->calls != authorization->reject_on;
}

static companion_s3_cota_floor_backend_t backend(memory_t *memory) {
    return (companion_s3_cota_floor_backend_t){
        .context = memory, .read = read_slot, .write = write_slot, .sync = sync_slot};
}

static bool provision(memory_t *memory, uint32_t floor) {
    companion_s3_cota_floor_record_t initial = {.generation = 1U, .floor = floor};
    memset(memory, 0, sizeof(*memory));
    if (!companion_s3_cota_floor_record_encode(&initial, memory->durable[0])) {
        return false;
    }
    memcpy(memory->durable[1], memory->durable[0], sizeof(memory->durable[0]));
    return true;
}

int main(void) {
    memory_t memory;
    companion_s3_cota_floor_backend_t storage;
    companion_s3_cota_floor_journal_t journal = {0};
    companion_s3_cota_floor_journal_t reopened = {0};
    companion_s3_cota_floor_snapshot_t snapshot = {0};
    companion_s3_cota_floor_record_t record = {0};
    authorization_t grant = {.allowed = true};
    uint8_t decision[32];
    uint8_t other_decision[32];
    uint8_t saved[COMPANION_S3_COTA_FLOOR_RECORD_BYTES];

    memset(&memory, 0, sizeof(memory));
    memset(memory.durable, UINT8_MAX, sizeof(memory.durable));
    storage = backend(&memory);
    CHECK(!companion_s3_cota_floor_journal_load(&storage, &snapshot));
    CHECK(!companion_s3_cota_floor_journal_init(&journal, &storage));
    CHECK(provision(&memory, 3U));
    storage = backend(&memory);
    CHECK(companion_s3_cota_floor_journal_load(&storage, &snapshot));
    CHECK(snapshot.record.generation == 1U && snapshot.record.floor == 3U && snapshot.slot == 0U);
    CHECK(companion_s3_cota_floor_record_decode(memory.durable[0], &record));
    CHECK(record.transaction_id == 0U);
    CHECK(companion_s3_cota_floor_journal_init(&journal, &storage));

    memcpy(saved, memory.durable[1], sizeof(saved));
    memory.durable[1][24] ^= 1U;
    CHECK(!companion_s3_cota_floor_journal_load(&storage, &snapshot));
    memcpy(memory.durable[1], saved, sizeof(saved));
    memory.durable[1][12] ^= 1U;
    CHECK(!companion_s3_cota_floor_journal_load(&storage, &snapshot));
    memcpy(memory.durable[1], saved, sizeof(saved));
    memset(memory.durable[1], UINT8_MAX, sizeof(memory.durable[1]));
    CHECK(!companion_s3_cota_floor_journal_load(&storage, &snapshot));
    memcpy(memory.durable[1], saved, sizeof(saved));
    record.floor = 4U;
    CHECK(companion_s3_cota_floor_record_encode(&record, memory.durable[1]));
    CHECK(!companion_s3_cota_floor_journal_load(&storage, &snapshot));
    record.generation = 2U;
    record.floor = 5U;
    record.previous_floor = 2U;
    record.transaction_id = 7U;
    memset(record.decision_sha256, 0xa5, sizeof(record.decision_sha256));
    CHECK(companion_s3_cota_floor_record_encode(&record, memory.durable[1]));
    CHECK(!companion_s3_cota_floor_journal_load(&storage, &snapshot));
    memcpy(memory.durable[1], saved, sizeof(saved));

    memset(decision, 0xa5, sizeof(decision));
    memset(other_decision, 0xb6, sizeof(other_decision));
    CHECK(!companion_s3_cota_floor_journal_advance(&journal, 3U, 3U, 7U, decision, authorize,
                                                   &grant, &snapshot));
    CHECK(!companion_s3_cota_floor_journal_advance(&journal, 2U, 5U, 7U, decision, authorize,
                                                   &grant, &snapshot));
    grant.allowed = false;
    CHECK(!companion_s3_cota_floor_journal_advance(&journal, 3U, 5U, 7U, decision, authorize,
                                                   &grant, &snapshot));
    CHECK(memory.writes == 0U && !journal.faulted);
    grant.allowed = true;
    CHECK(companion_s3_cota_floor_journal_advance(&journal, 3U, 5U, 7U, decision, authorize, &grant,
                                                  &snapshot));
    CHECK(snapshot.record.floor == 5U && snapshot.record.generation == 2U && snapshot.slot == 1U);
    CHECK(memory.writes == 1U && memory.syncs == 1U);
    CHECK(companion_s3_cota_floor_journal_init(&reopened, &storage));
    CHECK(companion_s3_cota_floor_journal_advance(&reopened, 3U, 5U, 7U, decision, authorize,
                                                  &grant, &snapshot));
    CHECK(memory.writes == 1U);
    CHECK(!companion_s3_cota_floor_journal_advance(&reopened, 3U, 5U, 7U, other_decision, authorize,
                                                   &grant, &snapshot));
    CHECK(!companion_s3_cota_floor_journal_advance(&reopened, 2U, 5U, 7U, decision, authorize,
                                                   &grant, &snapshot));
    CHECK(!companion_s3_cota_floor_journal_advance(&reopened, 5U, 6U, 7U, other_decision, authorize,
                                                   &grant, &snapshot));
    CHECK(companion_s3_cota_floor_journal_advance(&reopened, 5U, 6U, 8U, other_decision, authorize,
                                                  &grant, &snapshot));
    CHECK(snapshot.record.floor == 6U && snapshot.record.generation == 3U && snapshot.slot == 0U);

    CHECK(provision(&memory, 3U));
    storage = backend(&memory);
    journal = (companion_s3_cota_floor_journal_t){0};
    CHECK(companion_s3_cota_floor_journal_init(&journal, &storage));
    memory.fail_write = true;
    CHECK(!companion_s3_cota_floor_journal_advance(&journal, 3U, 5U, 7U, decision, authorize,
                                                   &grant, &snapshot));
    CHECK(journal.faulted);
    CHECK(!companion_s3_cota_floor_journal_advance(&journal, 3U, 5U, 7U, decision, authorize,
                                                   &grant, &snapshot));
    memory.fail_write = false;
    CHECK(companion_s3_cota_floor_journal_init(&reopened, &storage));
    CHECK(companion_s3_cota_floor_journal_advance(&reopened, 3U, 5U, 7U, decision, authorize,
                                                  &grant, &snapshot));

    CHECK(provision(&memory, 3U));
    storage = backend(&memory);
    journal = (companion_s3_cota_floor_journal_t){0};
    CHECK(companion_s3_cota_floor_journal_init(&journal, &storage));
    memory.fail_sync_mode = 2U;
    CHECK(!companion_s3_cota_floor_journal_advance(&journal, 3U, 5U, 7U, decision, authorize,
                                                   &grant, &snapshot));
    CHECK(journal.faulted);
    memory.fail_sync_mode = 0U;
    CHECK(companion_s3_cota_floor_journal_init(&reopened, &storage));
    CHECK(companion_s3_cota_floor_journal_snapshot(&reopened, &snapshot));
    CHECK(snapshot.record.floor == 5U);
    CHECK(companion_s3_cota_floor_journal_advance(&reopened, 3U, 5U, 7U, decision, authorize,
                                                  &grant, &snapshot));
    CHECK(memory.writes == 1U);

    CHECK(provision(&memory, 3U));
    storage = backend(&memory);
    journal = (companion_s3_cota_floor_journal_t){0};
    CHECK(companion_s3_cota_floor_journal_init(&journal, &storage));
    grant.calls = 0U;
    grant.reject_on = 2U;
    CHECK(!companion_s3_cota_floor_journal_advance(&journal, 3U, 5U, 7U, decision, authorize,
                                                   &grant, &snapshot));
    CHECK(journal.faulted);
    grant.reject_on = 0U;

    CHECK(provision(&memory, 3U));
    storage = backend(&memory);
    journal = (companion_s3_cota_floor_journal_t){0};
    CHECK(companion_s3_cota_floor_journal_init(&journal, &storage));
    memory.corrupt_read_on = memory.reads + 3U;
    CHECK(!companion_s3_cota_floor_journal_advance(&journal, 3U, 5U, 7U, decision, authorize,
                                                   &grant, &snapshot));
    CHECK(journal.faulted);
    memory.corrupt_read_on = 0U;
    CHECK(companion_s3_cota_floor_journal_init(&reopened, &storage));
    CHECK(companion_s3_cota_floor_journal_snapshot(&reopened, &snapshot));
    CHECK(snapshot.record.floor == 5U);

    if (failures != 0) {
        fprintf(stderr, "protected floor journal checks failed: %d\n", failures);
        return 1;
    }
    puts("protected floor journal checks passed");
    return 0;
}
