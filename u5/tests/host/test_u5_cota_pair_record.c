#include "u5_cota_pair_record.h"
#include "u5_ota_partitions.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    uint8_t copies[2][U5_COTA_PAIR_RECORD_BYTES];
    bool fail[2];
    unsigned reads;
} fixture_t;

static bool read_copy(void *context, uint8_t slot, uint8_t *bytes, size_t length) {
    fixture_t *fixture = context;
    assert(slot < 2U && length == U5_COTA_PAIR_RECORD_BYTES);
    ++fixture->reads;
    if (fixture->fail[slot]) {
        return false;
    }
    memcpy(bytes, fixture->copies[slot], length);
    return true;
}

static void fix_crc(uint8_t *wire) {
    uint32_t crc = UINT32_MAX;
    for (size_t i = 0U; i < 66U; ++i) {
        crc ^= wire[i];
        for (unsigned bit = 0U; bit < 8U; ++bit) {
            crc = (crc >> 1U) ^ ((crc & 1U) ? UINT32_C(0xedb88320) : 0U);
        }
    }
    crc = ~crc;
    for (size_t i = 0U; i < 4U; ++i) {
        wire[66U + i] = (uint8_t)(crc >> (i * 8U));
    }
}

static void refused(fixture_t *fixture, const uint8_t uid[12]) {
    u5_cota_pair_record_t record;
    memset(&record, 0xa5, sizeof(record));
    assert(!u5_cota_pair_record_load(read_copy, fixture, uid, &record));
    const uint8_t *bytes = (const uint8_t *)&record;
    for (size_t i = 0U; i < sizeof(record); ++i) {
        assert(bytes[i] == 0U);
    }
}

typedef struct {
    uint8_t copies[2][U5_COTA_PAIR_STORAGE_BYTES];
    unsigned programs, reads, guards, fail_program, fail_read, revoke;
    size_t persist_bytes;
} writer_t;

static writer_t blank_writer(void) {
    writer_t writer = {.persist_bytes = U5_COTA_PAIR_PROGRAM_BYTES};
    memset(writer.copies, 0xff, sizeof(writer.copies));
    return writer;
}

static bool writer_read(void *context, uint8_t slot, uint8_t *bytes, size_t length) {
    writer_t *writer = context;
    assert(slot < 2U && length == U5_COTA_PAIR_STORAGE_BYTES);
    if (++writer->reads == writer->fail_read) {
        return false;
    }
    memcpy(bytes, writer->copies[slot], length);
    return true;
}

static bool writer_program(void *context, uint8_t slot, size_t offset, const uint8_t *bytes,
                           size_t length) {
    writer_t *writer = context;
    assert(slot < 2U && length == U5_COTA_PAIR_PROGRAM_BYTES &&
           offset <= U5_COTA_PAIR_STORAGE_BYTES - length && offset % length == 0U &&
           (uintptr_t)bytes % length == 0U);
    for (size_t i = 0U; i < length; ++i) {
        assert(writer->copies[slot][offset + i] == 0xff); /* Never reprogram ECC. */
    }
    if (++writer->programs == writer->fail_program) {
        memcpy(writer->copies[slot] + offset, bytes, writer->persist_bytes);
        return false; /* Model failure both before and after a durable effect. */
    }
    memcpy(writer->copies[slot] + offset, bytes, length);
    return true;
}

static bool writer_guard(void *context, const u5_cota_pair_record_t *record) {
    writer_t *writer = context;
    assert(record != NULL);
    ++writer->guards;
    return writer->revoke == 0U || writer->guards < writer->revoke;
}

static u5_cota_pair_install_result_t install(writer_t *writer, const uint8_t uid[12],
                                             const u5_cota_pair_record_t *record) {
    const u5_cota_pair_install_config_t config = {
        .context = writer, .read = writer_read, .program = writer_program, .guard = writer_guard};
    return u5_cota_pair_record_install(&config, uid, record);
}

static void test_writer(const uint8_t wire[U5_COTA_PAIR_RECORD_BYTES], const uint8_t uid[12],
                        const u5_cota_pair_record_t *record) {
    writer_t good = blank_writer();
    assert(install(&good, uid, record) == U5_COTA_PAIR_INSTALL_INSTALLED);
    assert(good.programs == 10U);
    for (size_t slot = 0U; slot < 2U; ++slot) {
        assert(memcmp(good.copies[slot], wire, U5_COTA_PAIR_RECORD_BYTES) == 0);
        for (size_t i = U5_COTA_PAIR_RECORD_BYTES; i < U5_COTA_PAIR_STORAGE_BYTES; ++i) {
            assert(good.copies[slot][i] == 0xff);
        }
    }
    const unsigned baseline_reads = good.reads, baseline_guards = good.guards;
    assert(install(&good, uid, record) == U5_COTA_PAIR_INSTALL_PRESENT && good.programs == 10U);
    for (size_t slot = 0U; slot < 2U; ++slot) {
        writer_t missing = good;
        memset(missing.copies[slot], 0xff, U5_COTA_PAIR_STORAGE_BYTES);
        missing.programs = 0U;
        assert(install(&missing, uid, record) == U5_COTA_PAIR_INSTALL_INSTALLED);
        assert(missing.programs == 5U);
    }
    /* Every program cut, including durable failure and torn quadwords. Exact
     * complete units resume; differing partial units cannot authorize erase. */
    for (unsigned fail = 1U; fail <= 10U; ++fail) {
        for (size_t persisted = 0U; persisted <= U5_COTA_PAIR_PROGRAM_BYTES; ++persisted) {
            writer_t interrupted = blank_writer();
            interrupted.fail_program = fail;
            interrupted.persist_bytes = persisted;
            assert(install(&interrupted, uid, record) == U5_COTA_PAIR_INSTALL_UNCERTAIN);
            const unsigned slot = (fail - 1U) / 5U;
            const size_t offset = ((fail - 1U) % 5U) * U5_COTA_PAIR_PROGRAM_BYTES;
            bool exact = memcmp(interrupted.copies[slot] + offset, good.copies[slot] + offset,
                                U5_COTA_PAIR_PROGRAM_BYTES) == 0;
            interrupted.fail_program = 0U;
            const unsigned before = interrupted.programs;
            u5_cota_pair_install_result_t retry = install(&interrupted, uid, record);
            if (persisted == 0U || exact) {
                assert(retry == U5_COTA_PAIR_INSTALL_INSTALLED ||
                       retry == U5_COTA_PAIR_INSTALL_PRESENT);
                assert(memcmp(interrupted.copies, good.copies, sizeof(good.copies)) == 0);
            } else {
                assert(retry == U5_COTA_PAIR_INSTALL_REFUSED && interrupted.programs == before);
            }
        }
    }
    for (unsigned revoke = 1U; revoke <= baseline_guards; ++revoke) {
        writer_t revoked = blank_writer();
        revoked.revoke = revoke;
        const u5_cota_pair_install_result_t result = install(&revoked, uid, record);
        assert(result == (revoked.programs == 0U ? U5_COTA_PAIR_INSTALL_REFUSED
                                                 : U5_COTA_PAIR_INSTALL_UNCERTAIN));
    }
    for (unsigned fail = 1U; fail <= baseline_reads; ++fail) {
        writer_t failed = blank_writer();
        failed.fail_read = fail;
        const u5_cota_pair_install_result_t result = install(&failed, uid, record);
        assert(result == (failed.programs == 0U ? U5_COTA_PAIR_INSTALL_REFUSED
                                                : U5_COTA_PAIR_INSTALL_UNCERTAIN));
    }
    for (size_t slot = 0U; slot < 2U; ++slot) {
        for (size_t i = 0U; i < U5_COTA_PAIR_STORAGE_BYTES; ++i) {
            writer_t conflict = good;
            conflict.copies[slot][i] ^= 1U;
            conflict.programs = 0U;
            assert(install(&conflict, uid, record) == U5_COTA_PAIR_INSTALL_REFUSED);
            assert(conflict.programs == 0U);
        }
    }
    writer_t invalid = blank_writer();
    uint8_t wrong_uid[12];
    memcpy(wrong_uid, uid, sizeof(wrong_uid));
    wrong_uid[0] ^= 1U;
    assert(install(&invalid, wrong_uid, record) == U5_COTA_PAIR_INSTALL_REFUSED);
    u5_cota_pair_record_t bad = *record;
    bad.generation = 0U;
    assert(install(&invalid, uid, &bad) == U5_COTA_PAIR_INSTALL_REFUSED);
    bad = *record;
    bad.s3_mac[0] |= 1U;
    assert(install(&invalid, uid, &bad) == U5_COTA_PAIR_INSTALL_REFUSED);
    bad = *record;
    memset(bad.pair_key, 0, sizeof(bad.pair_key));
    assert(install(&invalid, uid, &bad) == U5_COTA_PAIR_INSTALL_REFUSED);
    assert(install(&invalid, uid, NULL) == U5_COTA_PAIR_INSTALL_REFUSED);
    assert(u5_cota_pair_record_install(NULL, uid, record) == U5_COTA_PAIR_INSTALL_REFUSED);
    assert(invalid.reads == 0U && invalid.programs == 0U && invalid.guards == 0U);
    puts("U5 pair writer: independent CPR1 bytes, exact idempotence, all program cuts, "
         "guard/read faults, conflicts and identity refusals PASS");
}

int main(int argc, char **argv) {
    assert(argc == 2 && strlen(argv[1]) == U5_COTA_PAIR_RECORD_BYTES * 2U);
    fixture_t good = {0};
    for (size_t i = 0U; i < U5_COTA_PAIR_RECORD_BYTES; ++i) {
        unsigned value = 0U;
        const int scanned = sscanf(argv[1] + i * 2U, "%2x", &value);
        assert(scanned == 1);
        good.copies[0][i] = (uint8_t)value;
    }
    memcpy(good.copies[1], good.copies[0], U5_COTA_PAIR_RECORD_BYTES);
    uint8_t uid[12];
    memcpy(uid, good.copies[0] + 54U, sizeof(uid));
    u5_cota_pair_record_t record = {0};
    assert(u5_cota_pair_record_load(read_copy, &good, uid, &record));
    assert(good.reads == 2U && record.generation == 3U);
    assert(memcmp(record.pair_key, good.copies[0] + 8U, sizeof(record.pair_key)) == 0);
    assert(memcmp(record.s3_mac, good.copies[0] + 48U, sizeof(record.s3_mac)) == 0);
    assert(memcmp(record.u5_uid, uid, sizeof(uid)) == 0);
    test_writer(good.copies[0], uid, &record);

    for (size_t byte = 0U; byte < U5_COTA_PAIR_RECORD_BYTES; ++byte) {
        fixture_t bad = good;
        bad.copies[0][byte] ^= 1U;
        refused(&bad, uid); /* Mismatched copies, including valid record header. */
        memcpy(bad.copies[1], bad.copies[0], U5_COTA_PAIR_RECORD_BYTES);
        refused(&bad, uid); /* Matching corrupt copies still fail CRC/identity. */
    }
    for (size_t count = 0U; count < U5_COTA_PAIR_RECORD_BYTES; ++count) {
        fixture_t torn = good;
        memset(torn.copies[1] + count, 0xff, U5_COTA_PAIR_RECORD_BYTES - count);
        refused(&torn, uid);
    }
    for (size_t slot = 0U; slot < 2U; ++slot) {
        fixture_t bad = good;
        bad.fail[slot] = true;
        refused(&bad, uid);
    }
    static const size_t invalid_fields[] = {0U, 40U, 48U, 54U};
    for (size_t i = 0U; i < sizeof(invalid_fields) / sizeof(invalid_fields[0]); ++i) {
        fixture_t bad = good;
        bad.copies[0][invalid_fields[i]] ^= 1U;
        fix_crc(bad.copies[0]);
        memcpy(bad.copies[1], bad.copies[0], U5_COTA_PAIR_RECORD_BYTES);
        refused(&bad, uid); /* A valid CRC cannot grant identity or key-ID trust. */
    }
    fixture_t bad = good;
    memset(bad.copies[0] + 4U, 0, 4U);
    fix_crc(bad.copies[0]);
    memcpy(bad.copies[1], bad.copies[0], U5_COTA_PAIR_RECORD_BYTES);
    refused(&bad, uid);
    bad = good;
    memset(bad.copies[0] + 8U, 0, 32U);
    fix_crc(bad.copies[0]);
    memcpy(bad.copies[1], bad.copies[0], U5_COTA_PAIR_RECORD_BYTES);
    refused(&bad, uid);
    bad = good;
    memset(bad.copies[0] + 48U, 0, 6U);
    fix_crc(bad.copies[0]);
    memcpy(bad.copies[1], bad.copies[0], U5_COTA_PAIR_RECORD_BYTES);
    refused(&bad, uid);
    uid[0] ^= 1U;
    refused(&good, uid);
    memset(uid, 0, sizeof(uid));
    refused(&good, uid);
    assert(!u5_cota_pair_record_load(NULL, NULL, uid, &record));
    assert(!u5_cota_pair_record_load(read_copy, &good, NULL, &record));
    assert(!u5_cota_pair_record_load(read_copy, &good, uid, NULL));
    puts("U5 pair record: independent CPR1 vector, corrupt/torn copies, recipient/key-ID and "
         "fail-closed output PASS");
    return 0;
}
