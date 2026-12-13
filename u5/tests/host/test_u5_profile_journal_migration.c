#include "profile_emotion_persistence.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static size_t encode(uint32_t generation, bool available, uint8_t *record) {
    companion_u5_profile_emotion_service_t service;
    size_t length = 0U;

    companion_u5_profile_emotion_init(&service);
    service.profile_state_available = available;
    assert(companion_u5_profile_journal_encode(&service, generation, record,
                                               COMPANION_U5_PROFILE_JOURNAL_SLOT_BYTES, &length));
    return length;
}

static void expect_source(const uint8_t *persistent, size_t persistent_length,
                          const uint8_t *legacy, size_t legacy_length,
                          companion_u5_profile_journal_source_t expected_source,
                          uint32_t expected_generation) {
    companion_u5_profile_journal_source_t source = COMPANION_U5_PROFILE_JOURNAL_SOURCE_NONE;
    uint32_t generation = 0U;

    assert(companion_u5_profile_journal_select_migration_source(
        persistent, persistent_length, legacy, legacy_length, &source, &generation));
    assert(source == expected_source);
    assert(generation == expected_generation);
}

int main(void) {
    uint8_t persistent[COMPANION_U5_PROFILE_JOURNAL_SLOT_BYTES] = {0};
    uint8_t legacy[COMPANION_U5_PROFILE_JOURNAL_SLOT_BYTES] = {0};
    size_t persistent_length;
    size_t legacy_length;
    companion_u5_profile_journal_source_t source;
    uint32_t generation;

    legacy_length = encode(7U, false, legacy);
    expect_source(NULL, 0U, legacy, legacy_length, COMPANION_U5_PROFILE_JOURNAL_SOURCE_LEGACY, 7U);

    persistent_length = encode(8U, false, persistent);
    expect_source(persistent, persistent_length, legacy, legacy_length,
                  COMPANION_U5_PROFILE_JOURNAL_SOURCE_PERSISTENT, 8U);

    legacy_length = encode(9U, false, legacy);
    expect_source(persistent, persistent_length, legacy, legacy_length,
                  COMPANION_U5_PROFILE_JOURNAL_SOURCE_LEGACY, 9U);

    persistent_length = encode(10U, false, persistent);
    (void)memcpy(legacy, persistent, persistent_length);
    expect_source(persistent, persistent_length, legacy, persistent_length,
                  COMPANION_U5_PROFILE_JOURNAL_SOURCE_PERSISTENT, 10U);

    persistent_length = encode(11U, false, persistent);
    legacy_length = encode(11U, true, legacy);
    source = COMPANION_U5_PROFILE_JOURNAL_SOURCE_LEGACY;
    generation = 123U;
    assert(!companion_u5_profile_journal_select_migration_source(
        persistent, persistent_length, legacy, legacy_length, &source, &generation));
    assert(source == COMPANION_U5_PROFILE_JOURNAL_SOURCE_NONE);
    assert(generation == 0U);

    persistent_length = encode(12U, false, persistent);
    legacy_length = encode(11U, false, legacy);
    persistent[persistent_length - 1U] ^= 1U;
    expect_source(persistent, persistent_length, legacy, legacy_length,
                  COMPANION_U5_PROFILE_JOURNAL_SOURCE_LEGACY, 11U);

    persistent_length = encode(1U, false, persistent);
    legacy_length = encode(0x80000001UL, false, legacy);
    source = COMPANION_U5_PROFILE_JOURNAL_SOURCE_PERSISTENT;
    generation = 123U;
    assert(!companion_u5_profile_journal_select_migration_source(
        persistent, persistent_length, legacy, legacy_length, &source, &generation));
    assert(source == COMPANION_U5_PROFILE_JOURNAL_SOURCE_NONE);
    assert(generation == 0U);

    puts("Profile journal migration selection: PASS");
    return 0;
}
