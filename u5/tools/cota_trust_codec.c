#include "u5_cota_trust_policy.h"
#include "u5_ota_partitions.h"

#include <stdio.h>
#include <string.h>

#include <tinycrypt/constants.h>
#include <tinycrypt/sha256.h>

typedef struct {
    uint8_t records[2][COMPANION_U5_COTA_TRUST_RECORD_BYTES];
    unsigned erases;
    unsigned programs;
    unsigned reads;
} memory_storage_t;

_Static_assert(sizeof(((companion_u5_cota_key_t *)0)->id) == COMPANION_U5_COTA_HASH_BYTES,
               "COTA key ID must remain the SHA-256 digest size");
_Static_assert(COMPANION_U5_COTA_TRUST_RECORD_BYTES % COMPANION_U5_OTA_FLASH_PROGRAM_BYTES == 0U,
               "Initial Trust record must align to Flash program units");
_Static_assert(COMPANION_U5_COTA_TRUST_RECORD_BYTES <= COMPANION_U5_OTA_FLASH_PAGE_BYTES,
               "Initial Trust record must fit one erased Flash page");

static bool memory_read(void *context, uint8_t slot, uint8_t *record, size_t size) {
    memory_storage_t *memory = context;
    if (slot >= 2U || size != sizeof(memory->records[0])) {
        return false;
    }
    for (size_t index = 0U; index < size; ++index) {
        record[index] = memory->records[slot][index];
    }
    ++memory->reads;
    return true;
}

static bool memory_erase(void *context, uint8_t slot) {
    memory_storage_t *memory = context;
    if (slot != 0U) {
        return false;
    }
    for (size_t index = 0U; index < sizeof(memory->records[slot]); ++index) {
        memory->records[slot][index] = UINT8_MAX;
    }
    ++memory->erases;
    return true;
}

static bool memory_program(void *context, uint8_t slot, const uint8_t *record, size_t size) {
    memory_storage_t *memory = context;
    if (slot != 0U || size != sizeof(memory->records[0])) {
        return false;
    }
    for (size_t index = 0U; index < size; ++index) {
        memory->records[slot][index] = record[index];
    }
    ++memory->programs;
    return true;
}

static bool read_exact(const char *path, uint8_t *data, size_t size) {
    FILE *file = fopen(path, "rb");
    bool success;
    if (file == NULL) {
        return false;
    }
    success = fread(data, 1U, size, file) == size && fgetc(file) == EOF && ferror(file) == 0;
    return fclose(file) == 0 && success;
}

static bool write_new(const char *path, const uint8_t *data, size_t size) {
    FILE *file = fopen(path, "wbx");
    bool success;
    if (file == NULL) {
        return false;
    }
    success = fwrite(data, 1U, size, file) == size;
    return fclose(file) == 0 && success;
}

static int refuse(const char *message) { return fputs(message, stderr) == EOF ? 2 : 1; }

int main(int argc, char **argv) {
    companion_u5_cota_trust_snapshot_t initial = {
        .environment = "release",
        .keys = {{.id_bytes = COMPANION_U5_COTA_HASH_BYTES, .enabled = true}}};
    companion_u5_cota_trust_state_t selected = {0};
    companion_u5_cota_trust_state_t loaded = {0};
    companion_u5_cota_trust_snapshot_t decoded = {0};
    memory_storage_t memory = {0};
    const companion_u5_cota_trust_storage_t storage = {
        .context = &memory, .read = memory_read, .erase = memory_erase, .program = memory_program};
    uint8_t canonical[COMPANION_U5_COTA_TRUST_SNAPSHOT_MAX_BYTES];
    uint8_t digest[COMPANION_U5_COTA_HASH_BYTES];
    size_t canonical_length = 0U;
    uint32_t generation = 0U;
    struct tc_sha256_state_struct sha;
    if (argc != 5 || (strcmp(argv[1], "encode") != 0 && strcmp(argv[1], "check") != 0)) {
        return refuse("Usage: cota_trust_codec encode|check point.bin record.bin snapshot.cbor\n");
    }
    for (size_t slot = 0U; slot < COMPANION_U5_COTA_TRUST_SLOT_COUNT; ++slot) {
        for (size_t index = 0U; index < COMPANION_U5_COTA_TRUST_RECORD_BYTES; ++index) {
            memory.records[slot][index] = UINT8_MAX;
        }
    }
    if (!read_exact(argv[2], initial.keys[0].public_key, sizeof(initial.keys[0].public_key)) ||
        tc_sha256_init(&sha) != TC_CRYPTO_SUCCESS ||
        tc_sha256_update(&sha, initial.keys[0].public_key, sizeof(initial.keys[0].public_key)) !=
            TC_CRYPTO_SUCCESS ||
        tc_sha256_final(initial.keys[0].id, &sha) != TC_CRYPTO_SUCCESS ||
        !companion_u5_cota_trust_provision(&storage, &initial, &selected) ||
        !companion_u5_cota_trust_load(&storage, &loaded) || selected.slot != 0U ||
        selected.generation != 1U || loaded.slot != 0U || loaded.generation != 1U ||
        memory.erases != 1U || memory.programs != 1U || memory.reads != 5U ||
        !companion_u5_cota_trust_record_decode(memory.records[0], sizeof(memory.records[0]),
                                               &decoded, &generation) ||
        generation != 1U ||
        !companion_u5_cota_trust_snapshot_encode(&decoded, canonical, sizeof(canonical),
                                                 &canonical_length) ||
        !companion_u5_cota_trust_snapshot_hash(&decoded, digest)) {
        return refuse("Production Trust codec refused initial root\n");
    }
    if (strcmp(argv[1], "check") == 0) {
        uint8_t record[COMPANION_U5_COTA_TRUST_RECORD_BYTES];
        uint8_t snapshot[COMPANION_U5_COTA_TRUST_SNAPSHOT_MAX_BYTES];
        if (!read_exact(argv[3], record, sizeof(record)) ||
            !companion_u5_cota_trust_record_decode(record, sizeof(record), &decoded, &generation) ||
            generation != 1U || memcmp(record, memory.records[0], sizeof(record)) != 0 ||
            !read_exact(argv[4], snapshot, canonical_length) ||
            !companion_u5_cota_trust_snapshot_decode(snapshot, canonical_length, &decoded) ||
            memcmp(snapshot, canonical, canonical_length) != 0) {
            return refuse("Production Trust codec refused record/snapshot readback\n");
        }
    } else if (!write_new(argv[3], memory.records[0], sizeof(memory.records[0])) ||
               !write_new(argv[4], canonical, canonical_length)) {
        return refuse("Cannot publish new codec output files\n");
    }
    if (printf("{\"schemaVersion\":1,\"environment\":\"release\",\"epoch\":0,\"generation\":1,"
               "\"activeSlot\":0,\"recordBytes\":%lu,\"snapshotBytes\":%lu,\"flashStart\":%lu,"
               "\"flashBytes\":%lu,\"pageBytes\":%lu,\"programBytes\":%lu,\"trustSlot0\":%lu,"
               "\"trustSlot1\":%lu,\"admissionSlot0\":%lu,\"admissionSlot1\":%lu,"
               "\"installJournalStart\":%lu,\"installJournalBytes\":%lu,\"policySha256\":\"",
               (unsigned long)sizeof(memory.records[0]), (unsigned long)canonical_length,
               (unsigned long)COMPANION_U5_OTA_FLASH_START,
               (unsigned long)COMPANION_U5_OTA_FLASH_BYTES,
               (unsigned long)COMPANION_U5_OTA_FLASH_PAGE_BYTES,
               (unsigned long)COMPANION_U5_OTA_FLASH_PROGRAM_BYTES,
               (unsigned long)COMPANION_U5_OTA_TRUST_SLOT0_START,
               (unsigned long)COMPANION_U5_OTA_TRUST_SLOT1_START,
               (unsigned long)COMPANION_U5_OTA_ADMISSION_SLOT0_START,
               (unsigned long)COMPANION_U5_OTA_ADMISSION_SLOT1_START,
               (unsigned long)COMPANION_U5_COTA_INSTALL_JOURNAL_START,
               (unsigned long)COMPANION_U5_COTA_INSTALL_JOURNAL_BYTES) < 0) {
        return refuse("Cannot report codec metadata\n");
    }
    for (size_t index = 0U; index < sizeof(digest); ++index) {
        if (printf("%02x", (unsigned)digest[index]) < 0) {
            return refuse("Cannot report policy digest\n");
        }
    }
    if (puts("\"}") == EOF || fflush(stdout) == EOF) {
        return refuse("Cannot complete codec report\n");
    }
    return 0;
}
