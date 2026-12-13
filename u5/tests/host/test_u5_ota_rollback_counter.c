#include "u5_ota_rollback_counter.h"

#include <stdio.h>
#include <string.h>

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #condition);                           \
            return 1;                                                                              \
        }                                                                                          \
    } while (0)

typedef struct {
    uint8_t records[2][COMPANION_U5_OTA_ROLLBACK_RECORD_BYTES];
    bool fail_read;
    bool fail_erase;
    bool fail_program;
    bool corrupt_program;
    unsigned erase_count[2];
    unsigned program_count[2];
} mock_storage_t;

static bool mock_read(void *context, uint8_t slot, uint8_t *record, size_t size) {
    mock_storage_t *mock = context;
    if (mock->fail_read || slot > 1U || size != sizeof(mock->records[slot])) {
        return false;
    }
    memcpy(record, mock->records[slot], size);
    return true;
}

static bool mock_erase(void *context, uint8_t slot) {
    mock_storage_t *mock = context;
    if (mock->fail_erase || slot > 1U) {
        return false;
    }
    memset(mock->records[slot], 0xff, sizeof(mock->records[slot]));
    mock->erase_count[slot]++;
    return true;
}

static bool mock_program(void *context, uint8_t slot, const uint8_t *record, size_t size) {
    mock_storage_t *mock = context;
    if (mock->fail_program || slot > 1U || size != sizeof(mock->records[slot])) {
        return false;
    }
    memcpy(mock->records[slot], record, size);
    if (mock->corrupt_program) {
        mock->records[slot][4] ^= 1U;
    }
    mock->program_count[slot]++;
    return true;
}

static void mock_init(mock_storage_t *mock) {
    memset(mock, 0, sizeof(*mock));
    memset(mock->records, 0xff, sizeof(mock->records));
}

int main(void) {
    uint8_t slot0[COMPANION_U5_OTA_ROLLBACK_RECORD_BYTES];
    uint8_t slot1[COMPANION_U5_OTA_ROLLBACK_RECORD_BYTES];
    companion_u5_ota_rollback_counter_t selected;
    uint32_t counter;
    uint32_t generation;
    mock_storage_t mock;
    companion_u5_ota_rollback_storage_t storage = {
        .context = &mock,
        .read = mock_read,
        .erase = mock_erase,
        .program = mock_program,
    };

    memset(slot0, 0xff, sizeof(slot0));
    memset(slot1, 0xff, sizeof(slot1));
    CHECK(!companion_u5_ota_rollback_counter_select(slot0, slot1, &selected));

    CHECK(companion_u5_ota_rollback_record_encode(7U, 1U, slot0, sizeof(slot0)));
    CHECK(companion_u5_ota_rollback_record_decode(slot0, sizeof(slot0), &counter, &generation));
    CHECK(counter == 7U && generation == 1U);
    CHECK(companion_u5_ota_rollback_counter_select(slot0, slot1, &selected));
    CHECK(selected.counter == 7U && selected.generation == 1U && selected.slot == 0U);
    CHECK(!companion_u5_ota_rollback_counter_accepts(&selected, 6U));
    CHECK(companion_u5_ota_rollback_counter_accepts(&selected, 7U));
    CHECK(companion_u5_ota_rollback_counter_accepts(&selected, 8U));
    CHECK(!companion_u5_ota_rollback_counter_admits(&selected, 7U));
    CHECK(companion_u5_ota_rollback_counter_admits(&selected, 8U));

    CHECK(companion_u5_ota_rollback_record_encode(9U, 2U, slot1, sizeof(slot1)));
    CHECK(companion_u5_ota_rollback_counter_select(slot0, slot1, &selected));
    CHECK(selected.counter == 9U && selected.slot == 1U);

    slot1[5] ^= 1U;
    CHECK(companion_u5_ota_rollback_counter_select(slot0, slot1, &selected));
    CHECK(selected.counter == 7U && selected.slot == 0U);

    CHECK(companion_u5_ota_rollback_record_encode(11U, UINT32_MAX, slot0, sizeof(slot0)));
    CHECK(companion_u5_ota_rollback_record_encode(12U, 0U, slot1, sizeof(slot1)));
    CHECK(companion_u5_ota_rollback_counter_select(slot0, slot1, &selected));
    CHECK(selected.counter == 12U && selected.slot == 1U);

    CHECK(companion_u5_ota_rollback_record_encode(20U, 0U, slot0, sizeof(slot0)));
    CHECK(companion_u5_ota_rollback_record_encode(21U, UINT32_C(0x80000000), slot1, sizeof(slot1)));
    CHECK(!companion_u5_ota_rollback_counter_select(slot0, slot1, &selected));

    CHECK(companion_u5_ota_rollback_record_encode(20U, 7U, slot0, sizeof(slot0)));
    CHECK(companion_u5_ota_rollback_record_encode(21U, 7U, slot1, sizeof(slot1)));
    CHECK(!companion_u5_ota_rollback_counter_select(slot0, slot1, &selected));

    slot0[0] = 0U;
    slot1[0] = 0U;
    CHECK(!companion_u5_ota_rollback_counter_select(slot0, slot1, &selected));
    CHECK(!companion_u5_ota_rollback_record_decode(NULL, sizeof(slot0), &counter, &generation));
    CHECK(!companion_u5_ota_rollback_counter_accepts(NULL, 1U));

    mock_init(&mock);
    CHECK(companion_u5_ota_rollback_counter_load(&storage, &selected));
    CHECK(selected.initialized && selected.counter == 0U && selected.slot == UINT8_MAX);
    CHECK(companion_u5_ota_rollback_counter_update(&storage, 3U, &selected));
    CHECK(selected.counter == 3U && selected.generation == 0U && selected.slot == 0U);
    CHECK(mock.erase_count[0] == 1U && mock.program_count[0] == 1U);
    CHECK(companion_u5_ota_rollback_counter_update(&storage, 3U, &selected));
    CHECK(mock.erase_count[0] == 1U && mock.erase_count[1] == 0U);
    CHECK(!companion_u5_ota_rollback_counter_update(&storage, 2U, &selected));

    mock.fail_erase = true;
    CHECK(!companion_u5_ota_rollback_counter_update(&storage, 4U, &selected));
    mock.fail_erase = false;
    CHECK(companion_u5_ota_rollback_counter_load(&storage, &selected));
    CHECK(selected.counter == 3U && selected.slot == 0U);

    mock.fail_program = true;
    CHECK(!companion_u5_ota_rollback_counter_update(&storage, 4U, &selected));
    mock.fail_program = false;
    CHECK(companion_u5_ota_rollback_counter_load(&storage, &selected));
    CHECK(selected.counter == 3U && selected.slot == 0U);

    mock.corrupt_program = true;
    CHECK(!companion_u5_ota_rollback_counter_update(&storage, 4U, &selected));
    mock.corrupt_program = false;
    CHECK(companion_u5_ota_rollback_counter_load(&storage, &selected));
    CHECK(selected.counter == 3U && selected.slot == 0U);

    CHECK(companion_u5_ota_rollback_counter_update(&storage, 4U, &selected));
    CHECK(selected.counter == 4U && selected.generation == 1U && selected.slot == 1U);
    CHECK(companion_u5_ota_rollback_record_decode(mock.records[0], sizeof(mock.records[0]),
                                                  &counter, &generation));
    CHECK(counter == 3U);

    mock.fail_read = true;
    CHECK(!companion_u5_ota_rollback_counter_load(&storage, &selected));
    mock.fail_read = false;
    memset(mock.records[0], 0U, sizeof(mock.records[0]));
    memset(mock.records[1], 0U, sizeof(mock.records[1]));
    CHECK(!companion_u5_ota_rollback_counter_load(&storage, &selected));
    puts("U5 OTA rollback counter: PASS");
    return 0;
}
