#include "bootutil/fault_injection_hardening.h"
#include "bootutil/security_cnt.h"
#include "u5_ota_rollback_counter.h"
#include "u5_ota_rollback_counter_target.h"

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
    bool fail;
    unsigned writes;
} mock_storage_t;

static mock_storage_t mock;

static bool read_record(void *context, uint8_t slot, uint8_t *record, size_t size) {
    mock_storage_t *state = context;
    if (state->fail || slot > 1U || size != sizeof(state->records[slot])) {
        return false;
    }
    memcpy(record, state->records[slot], size);
    return true;
}

static bool erase_record(void *context, uint8_t slot) {
    mock_storage_t *state = context;
    if (state->fail || slot > 1U) {
        return false;
    }
    memset(state->records[slot], 0xff, sizeof(state->records[slot]));
    return true;
}

static bool program_record(void *context, uint8_t slot, const uint8_t *record, size_t size) {
    mock_storage_t *state = context;
    if (state->fail || slot > 1U || size != sizeof(state->records[slot])) {
        return false;
    }
    memcpy(state->records[slot], record, size);
    state->writes++;
    return true;
}

const companion_u5_ota_rollback_storage_t *companion_u5_ota_rollback_target_storage(void) {
    static const companion_u5_ota_rollback_storage_t storage = {
        .context = &mock,
        .read = read_record,
        .erase = erase_record,
        .program = program_record,
    };
    return &storage;
}

int main(void) {
    fih_int value;
    memset(&mock, 0, sizeof(mock));
    memset(mock.records, 0xff, sizeof(mock.records));

    CHECK(FIH_EQ(boot_nv_security_counter_init(), FIH_SUCCESS));
    CHECK(FIH_EQ(boot_nv_security_counter_get(0U, &value), FIH_SUCCESS));
    CHECK((uint32_t)fih_int_decode(value) == 0U);
    CHECK(FIH_NOT_EQ(boot_nv_security_counter_get(1U, &value), FIH_SUCCESS));
    CHECK(FIH_NOT_EQ(boot_nv_security_counter_get(0U, NULL), FIH_SUCCESS));
    CHECK(FIH_EQ(boot_nv_security_counter_is_update_possible(0U, 5U), FIH_SUCCESS));
    CHECK(FIH_NOT_EQ(boot_nv_security_counter_is_update_possible(1U, 5U), FIH_SUCCESS));
    CHECK(boot_nv_security_counter_update(0U, 5U) == 0);
    CHECK(mock.writes == 1U);
    CHECK(boot_nv_security_counter_update(0U, 5U) == 0);
    CHECK(mock.writes == 1U);
    CHECK(boot_nv_security_counter_update(0U, 4U) != 0);
    CHECK(boot_nv_security_counter_update(1U, 6U) != 0);
    CHECK(FIH_EQ(boot_nv_security_counter_get(0U, &value), FIH_SUCCESS));
    CHECK((uint32_t)fih_int_decode(value) == 5U);

    mock.fail = true;
    CHECK(FIH_NOT_EQ(boot_nv_security_counter_init(), FIH_SUCCESS));
    CHECK(FIH_NOT_EQ(boot_nv_security_counter_get(0U, &value), FIH_SUCCESS));
    CHECK(FIH_NOT_EQ(boot_nv_security_counter_is_update_possible(0U, 6U), FIH_SUCCESS));
    CHECK(boot_nv_security_counter_update(0U, 6U) != 0);
    puts("U5 OTA MCUboot security counter: PASS");
    return 0;
}
