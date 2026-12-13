#include "u5_cota_install_owner.h"
#include "u5_ota_partitions.h"

#include <tinycrypt/sha256.h>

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
    uint8_t journal[COMPANION_U5_COTA_INSTALL_JOURNAL_BYTES];
    uint8_t secondary[COMPANION_U5_OTA_SECONDARY_BYTES];
    bool programmed[COMPANION_U5_OTA_SECONDARY_BYTES / COMPANION_U5_OTA_FLASH_PROGRAM_BYTES];
    bool power;
    bool safe;
    bool boot_valid;
    bool armed;
    bool drop_power_on_arm;
    uint32_t journal_erases;
    uint32_t image_erases;
    uint32_t image_writes;
    uint32_t read_bytes;
    bool fail_journal_program;
    bool fail_image_read;
    bool fail_image_write;
    companion_u5_cota_trial_boot_state_t trial_boot_state;
} fixture_t;

static void put16(uint8_t *bytes, uint16_t value) {
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8U);
}

static void put32(uint8_t *bytes, uint32_t value) {
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8U);
    bytes[2] = (uint8_t)(value >> 16U);
    bytes[3] = (uint8_t)(value >> 24U);
}

static bool read_journal(void *context, uint32_t offset, uint8_t *bytes, size_t length) {
    fixture_t *f = context;
    if (f == NULL || bytes == NULL || offset > sizeof(f->journal) ||
        length > sizeof(f->journal) - offset) {
        return false;
    }
    f->read_bytes += (uint32_t)length;
    memcpy(bytes, f->journal + offset, length);
    return true;
}

static bool erase_journal(void *context, uint32_t offset) {
    fixture_t *f = context;
    if (f == NULL) {
        return false;
    }
    if (offset % COMPANION_U5_OTA_FLASH_PAGE_BYTES != 0U ||
        offset > sizeof(f->journal) - COMPANION_U5_OTA_FLASH_PAGE_BYTES) {
        return false;
    }
    f->journal_erases++;
    memset(f->journal + offset, 0xff, COMPANION_U5_OTA_FLASH_PAGE_BYTES);
    return true;
}

static bool program_journal(void *context, uint32_t offset, const uint8_t *bytes, size_t length) {
    fixture_t *f = context;
    if (f == NULL || f->fail_journal_program || bytes == NULL || offset % 16U != 0U ||
        length % 16U != 0U || offset > sizeof(f->journal) || length > sizeof(f->journal) - offset) {
        return false;
    }
    for (size_t index = 0U; index < length; ++index) {
        if (f->journal[offset + index] != UINT8_MAX) {
            return false;
        }
        f->journal[offset + index] &= bytes[index];
    }
    return true;
}

static bool read_image(void *context, uint32_t offset, uint8_t *bytes, size_t length) {
    fixture_t *f = context;
    if (f == NULL || bytes == NULL || offset > sizeof(f->secondary) ||
        length > sizeof(f->secondary) - offset) {
        return false;
    }
    f->read_bytes += (uint32_t)length;
    memcpy(bytes, f->secondary + offset, length);
    return true;
}

static bool erase_image(void *context, uint32_t address, uint32_t bytes) {
    fixture_t *f = context;
    const uint32_t offset = address - COMPANION_U5_OTA_SECONDARY_START;
    if (f == NULL || address < COMPANION_U5_OTA_SECONDARY_START || offset > sizeof(f->secondary) ||
        bytes != COMPANION_U5_OTA_FLASH_PAGE_BYTES || bytes > sizeof(f->secondary) - offset) {
        return false;
    }
    memset(f->secondary + offset, 0xff, bytes);
    memset(f->programmed + offset / COMPANION_U5_OTA_FLASH_PROGRAM_BYTES, 0,
           bytes / COMPANION_U5_OTA_FLASH_PROGRAM_BYTES * sizeof(f->programmed[0]));
    ++f->image_erases;
    return true;
}

static bool write_image(void *context, uint32_t address, const uint8_t *bytes, size_t length) {
    fixture_t *f = context;
    const uint32_t offset = address - COMPANION_U5_OTA_SECONDARY_START;
    if (f == NULL || f->fail_image_write || bytes == NULL ||
        address < COMPANION_U5_OTA_SECONDARY_START || offset > sizeof(f->secondary) ||
        length > sizeof(f->secondary) - offset ||
        offset % COMPANION_U5_OTA_FLASH_PROGRAM_BYTES != 0U ||
        length != COMPANION_U5_OTA_FLASH_PROGRAM_BYTES ||
        f->programmed[offset / COMPANION_U5_OTA_FLASH_PROGRAM_BYTES]) {
        return false;
    }
    for (size_t index = 0U; index < length; ++index) {
        if (f->secondary[offset + index] != UINT8_MAX) {
            return false;
        }
    }
    memcpy(f->secondary + offset, bytes, length);
    f->programmed[offset / COMPANION_U5_OTA_FLASH_PROGRAM_BYTES] = true;
    ++f->image_writes;
    return true;
}

static bool staging_read(void *context, uint32_t address, uint8_t *bytes, size_t length) {
    fixture_t *f = context;
    const uint32_t offset = address - COMPANION_U5_OTA_SECONDARY_START;
    if (f == NULL || f->fail_image_read || bytes == NULL ||
        address < COMPANION_U5_OTA_SECONDARY_START || offset > sizeof(f->secondary) ||
        length > sizeof(f->secondary) - offset) {
        return false;
    }
    f->read_bytes += (uint32_t)length;
    memcpy(bytes, f->secondary + offset, length);
    return true;
}

static bool power(void *context) { return ((fixture_t *)context)->power; }

static bool safety(void *context) { return ((fixture_t *)context)->safe; }

static bool boot_valid(void *context, const companion_u5_cota_image_identity_t *identity) {
    return ((fixture_t *)context)->boot_valid && identity != NULL;
}

static bool arm(void *context, const companion_u5_cota_image_identity_t *identity) {
    fixture_t *f = context;
    if (f == NULL || identity == NULL) {
        return false;
    }
    f->armed = true;
    if (f->drop_power_on_arm) {
        f->power = false;
    }
    return true;
}

static companion_u5_cota_trial_boot_state_t
trial_boot_state(void *context, const companion_u5_cota_image_identity_t *identity) {
    fixture_t *f = context;
    return f != NULL && identity != NULL ? f->trial_boot_state
                                         : COMPANION_U5_COTA_TRIAL_BOOT_INVALID;
}

static void reset(void *context) { (void)context; }

static void identity_wire(const char marker[4], uint8_t action,
                          const companion_u5_cota_image_identity_t *identity, uint8_t output[112]) {
    memset(output, 0, 112U);
    memcpy(output, marker, 4U);
    output[4] = action;
    output[5] = 1U;
    put32(output + 8U, identity->image_bytes);
    put32(output + 12U, identity->security_counter);
    memcpy(output + 16U, identity->manifest_sha256, 32U);
    memcpy(output + 48U, identity->admission_sha256, 32U);
    memcpy(output + 80U, identity->image_sha256, 32U);
}

static void write_wire(uint32_t offset, uint32_t total, const uint8_t *data, uint16_t length,
                       uint8_t output[512], size_t *wire_length) {
    memset(output, 0, 512U);
    memcpy(output, "CIW1", 4U);
    put32(output + 4U, offset);
    put16(output + 8U, length);
    put32(output + 12U, total);
    memcpy(output + 16U, data, length);
    *wire_length = 16U + length;
}

static bool digest(const uint8_t *bytes, size_t length, uint8_t output[32]) {
    struct tc_sha256_state_struct hash;
    return tc_sha256_init(&hash) == TC_CRYPTO_SUCCESS &&
           tc_sha256_update(&hash, bytes, length) == TC_CRYPTO_SUCCESS &&
           tc_sha256_final(output, &hash) == TC_CRYPTO_SUCCESS;
}

static bool recover_owner(companion_u5_cota_install_owner_t *owner, fixture_t *f) {
    const uint32_t erases = f->journal_erases + f->image_erases;
    const uint32_t writes = f->image_writes;
    for (unsigned step = 0U; step < 6000U; ++step) {
        if (owner->state != COMPANION_U5_COTA_INSTALL_RECOVERING) {
            return true;
        }
        const uint32_t before = f->read_bytes;
        if (!companion_u5_cota_install_owner_poll(owner) ||
            f->read_bytes - before > COMPANION_U5_COTA_INSTALL_RECOVERY_READ_BUDGET ||
            f->journal_erases + f->image_erases != erases || f->image_writes != writes) {
            return false;
        }
    }
    return false;
}

static bool seed_recovered_trial(const companion_u5_cota_install_owner_config_t *config,
                                 fixture_t *f, const companion_u5_cota_image_identity_t *identity,
                                 bool trial_armed) {
    companion_u5_cota_install_journal_t journal;
    uint8_t image[16];

    if (config == NULL || f == NULL || identity == NULL || identity->image_bytes != sizeof(image)) {
        return false;
    }
    memset(f, 0, sizeof(*f));
    memset(f->journal, UINT8_MAX, sizeof(f->journal));
    memset(f->secondary, UINT8_MAX, sizeof(f->secondary));
    f->power = f->safe = f->boot_valid = true;
    memset(image, 0x5a, sizeof(image));
    memcpy(f->secondary, image, sizeof(image));
    return companion_u5_cota_install_journal_begin(&config->journal_storage, 17U, identity,
                                                   &journal) &&
           companion_u5_cota_install_journal_append(&config->journal_storage, &journal,
                                                    COMPANION_U5_COTA_INSTALL_RECORD_ERASE_READY,
                                                    0U, 0U) &&
           companion_u5_cota_install_journal_commit_progress(
               &config->journal_storage, &journal, identity->image_bytes,
               companion_u5_cota_install_crc32(image, sizeof(image))) &&
           companion_u5_cota_install_journal_append(&config->journal_storage, &journal,
                                                    COMPANION_U5_COTA_INSTALL_RECORD_FINISHED,
                                                    identity->image_bytes, 0U) &&
           companion_u5_cota_install_journal_append(&config->journal_storage, &journal,
                                                    COMPANION_U5_COTA_INSTALL_RECORD_TRIAL_PENDING,
                                                    identity->image_bytes, 0U) &&
           (!trial_armed ||
            companion_u5_cota_install_journal_append(&config->journal_storage, &journal,
                                                     COMPANION_U5_COTA_INSTALL_RECORD_TRIAL_ARMED,
                                                     identity->image_bytes, 0U));
}

int main(void) {
    static fixture_t fixture;
    companion_u5_cota_install_owner_t owner;
    companion_u5_cota_image_identity_t identity = {.image_bytes = 1024U, .security_counter = 7U};
    companion_u5_cota_install_owner_config_t config;
    companion_u5_ota_staging_t staging;
    uint8_t expected[1024];
    uint8_t request[512];
    uint8_t response[48];
    size_t request_length;
    size_t response_length;
    uint8_t flags;

    memset(&fixture, 0, sizeof(fixture));
    memset(fixture.journal, 0xff, sizeof(fixture.journal));
    fixture.power = fixture.safe = fixture.boot_valid = true;
    for (size_t index = 0U; index < sizeof(expected); ++index) {
        expected[index] = (uint8_t)(0x20U + index);
    }
    memset(identity.manifest_sha256, 0x11, sizeof(identity.manifest_sha256));
    memset(identity.admission_sha256, 0x22, sizeof(identity.admission_sha256));
    CHECK(digest(expected, sizeof(expected), identity.image_sha256));
    config = (companion_u5_cota_install_owner_config_t){
        .journal_storage = {.context = &fixture,
                            .read = read_journal,
                            .erase_page = erase_journal,
                            .program = program_journal,
                            .read_image = read_image},
        .staging_backend = {.context = &fixture,
                            .erase = erase_image,
                            .write = write_image,
                            .read = staging_read},
        .stable_power = power,
        .safety_ok = safety,
        .validate_boot_image = boot_valid,
        .arm_trial = arm,
        .trial_boot_state = trial_boot_state,
        .request_reset = reset,
        .context = &fixture,
    };
    CHECK(companion_u5_cota_install_owner_init(&owner, &config));
    CHECK(companion_u5_cota_install_owner_bind_admission(&owner, 17U, &identity));
    CHECK(recover_owner(&owner, &fixture));

    identity_wire("CIB1", 2U, &identity, request);
    CHECK(companion_u5_cota_install_owner_handle(&owner, 5U, 17U, request, 112U, response,
                                                 sizeof(response), &response_length, &flags));
    CHECK(flags == 3U && fixture.journal_erases == 0U && fixture.journal[0] == 0xffU);

    identity_wire("CIB1", 1U, &identity, request);
    CHECK(companion_u5_cota_install_owner_handle(&owner, 5U, 17U, request, 112U, response,
                                                 sizeof(response), &response_length, &flags));
    CHECK(flags == 1U && response_length == 48U && response[5] == 1U);
    fixture.power = false;
    CHECK(companion_u5_cota_install_owner_poll(&owner));
    CHECK(owner.state == COMPANION_U5_COTA_INSTALL_BEGIN_PENDING);
    CHECK(fixture.image_erases == 0U && fixture.journal_erases == 0U);
    fixture.power = true;
    CHECK(companion_u5_cota_install_owner_poll(&owner));
    CHECK(owner.state == COMPANION_U5_COTA_INSTALL_PREPARING);
    for (uint32_t page = 0U;
         page < COMPANION_U5_OTA_SECONDARY_BYTES / COMPANION_U5_OTA_FLASH_PAGE_BYTES; ++page) {
        CHECK(companion_u5_cota_install_owner_poll(&owner));
        CHECK(fixture.image_erases == page + 1U);
        if (page + 1U < COMPANION_U5_OTA_SECONDARY_BYTES / COMPANION_U5_OTA_FLASH_PAGE_BYTES) {
            CHECK(owner.state == COMPANION_U5_COTA_INSTALL_PREPARING && !owner.journal.erase_ready);
        }
    }
    CHECK(owner.state == COMPANION_U5_COTA_INSTALL_READY && owner.journal.erase_ready);
    for (size_t index = 0U; index < sizeof(fixture.secondary); ++index) {
        CHECK(fixture.secondary[index] == UINT8_MAX);
    }

    write_wire(0U, 1024U, expected, 496U, request, &request_length);
    CHECK(companion_u5_cota_install_owner_handle(&owner, 6U, 18U, request, request_length, response,
                                                 sizeof(response), &response_length, &flags));
    CHECK(flags == 3U && response[0] == COMPANION_U5_COTA_IMAGE_ERROR_BINDING &&
          owner.journal.committed_bytes == 0U);
    /* Image reached Flash, but the journal failed before acknowledging it. */
    fixture.fail_journal_program = true;
    CHECK(companion_u5_cota_install_owner_handle(&owner, 6U, 17U, request, request_length, response,
                                                 sizeof(response), &response_length, &flags));
    CHECK(flags == 3U && owner.state == COMPANION_U5_COTA_INSTALL_FAULT);
    CHECK(owner.journal.committed_bytes == 0U && fixture.image_writes == 31U);
    fixture.fail_journal_program = false;
    CHECK(companion_u5_cota_install_owner_init(&owner, &config));
    CHECK(companion_u5_cota_install_owner_bind_admission(&owner, 17U, &identity));
    CHECK(recover_owner(&owner, &fixture));
    CHECK(owner.state == COMPANION_U5_COTA_INSTALL_READY && owner.journal.committed_bytes == 0U);
    CHECK(companion_u5_cota_install_owner_handle(&owner, 6U, 17U, request, request_length, response,
                                                 sizeof(response), &response_length, &flags));
    CHECK(flags == 1U && fixture.image_writes == 31U && owner.journal.committed_bytes == 496U);
    /* A second reset after just one hardware unit must resume the suffix only. */
    CHECK(write_image(&fixture, COMPANION_U5_OTA_SECONDARY_START + 496U, expected + 496U, 16U));
    CHECK(companion_u5_cota_install_owner_init(&owner, &config));
    CHECK(companion_u5_cota_install_owner_bind_admission(&owner, 17U, &identity));
    CHECK(recover_owner(&owner, &fixture));
    write_wire(496U, 1024U, expected + 496U, 496U, request, &request_length);
    CHECK(companion_u5_cota_install_owner_handle(&owner, 6U, 17U, request, request_length, response,
                                                 sizeof(response), &response_length, &flags));
    CHECK(companion_u5_cota_install_owner_handle(&owner, 6U, 17U, request, request_length, response,
                                                 sizeof(response), &response_length, &flags));
    CHECK(flags == 1U && response[5] == 1U);
    write_wire(992U, 1024U, expected + 992U, 32U, request, &request_length);
    CHECK(companion_u5_cota_install_owner_handle(&owner, 6U, 17U, request, request_length, response,
                                                 sizeof(response), &response_length, &flags));
    CHECK(owner.journal.committed_bytes == 1024U);
    CHECK(fixture.image_writes == 64U);

    identity_wire("CIF1", 1U, &identity, request);
    fixture.power = false;
    CHECK(companion_u5_cota_install_owner_handle(&owner, 7U, 17U, request, 112U, response,
                                                 sizeof(response), &response_length, &flags));
    CHECK(flags == 3U && response_length == 2U &&
          response[0] == COMPANION_U5_COTA_IMAGE_ERROR_POWER && response[1] == 0U);
    CHECK(owner.state == COMPANION_U5_COTA_INSTALL_READY && !owner.hash_initialized &&
          owner.journal.committed_bytes == 1024U && fixture.image_writes == 64U);
    fixture.power = true;
    fixture.safe = false;
    CHECK(companion_u5_cota_install_owner_handle(&owner, 7U, 17U, request, 112U, response,
                                                 sizeof(response), &response_length, &flags));
    CHECK(flags == 3U && response_length == 2U &&
          response[0] == COMPANION_U5_COTA_IMAGE_ERROR_SAFETY && response[1] == 0U);
    CHECK(owner.state == COMPANION_U5_COTA_INSTALL_READY && !owner.hash_initialized &&
          owner.journal.committed_bytes == 1024U && fixture.image_writes == 64U);
    fixture.safe = true;
    CHECK(companion_u5_cota_install_owner_handle(&owner, 7U, 17U, request, 112U, response,
                                                 sizeof(response), &response_length, &flags));
    CHECK(flags == 1U && owner.state == COMPANION_U5_COTA_INSTALL_CHECKING);
    CHECK(companion_u5_cota_install_owner_poll(&owner));
    CHECK(companion_u5_cota_install_owner_poll(&owner));
    CHECK(companion_u5_cota_install_owner_poll(&owner));
    CHECK(owner.state == COMPANION_U5_COTA_INSTALL_FINISHED && owner.journal.finished);

    identity_wire("CIT1", 1U, &identity, request);
    CHECK(companion_u5_cota_install_owner_handle(&owner, 8U, 17U, request, 112U, response,
                                                 sizeof(response), &response_length, &flags));
    CHECK(flags == 1U && response[4] == 1U && response[5] == 1U && response[6] == 3U);
    CHECK(fixture.armed && owner.state == COMPANION_U5_COTA_INSTALL_TRIAL_ARMED);
    CHECK(companion_u5_cota_install_owner_handle(&owner, 8U, 17U, request, 112U, response,
                                                 sizeof(response), &response_length, &flags));
    CHECK(flags == 1U && owner.state == COMPANION_U5_COTA_INSTALL_TRIAL_ARMED);

    /* Once MCUboot is armed, lost power before its durable acknowledgement
     * must fault rather
     * than invite an unsafe re-arm retry. */
    fixture.power = true;
    fixture.drop_power_on_arm = true;
    fixture.armed = false;
    owner.state = COMPANION_U5_COTA_INSTALL_FINISHED;
    owner.journal.trial_pending = false;
    owner.journal.trial_armed = false;
    CHECK(companion_u5_cota_install_owner_handle(&owner, 8U, 17U, request, 112U, response,
                                                 sizeof(response), &response_length, &flags));
    CHECK(flags == 3U && fixture.armed && owner.state == COMPANION_U5_COTA_INSTALL_FAULT);
    fixture.drop_power_on_arm = false;

    /* Torn nonmatching data must fail without programming or advancing. */
    CHECK(
        erase_image(&fixture, COMPANION_U5_OTA_SECONDARY_START, COMPANION_U5_OTA_FLASH_PAGE_BYTES));
    CHECK(companion_u5_ota_staging_resume(&staging, &config.staging_backend, 1024U, 0U));
    fixture.secondary[0] = 0U;
    fixture.image_writes = 0U;
    CHECK(!companion_u5_ota_staging_write(&staging, 0U, expected, 16U));
    CHECK(staging.faulted && staging.committed_bytes == 0U && fixture.image_writes == 0U);

    CHECK(
        erase_image(&fixture, COMPANION_U5_OTA_SECONDARY_START, COMPANION_U5_OTA_FLASH_PAGE_BYTES));
    CHECK(companion_u5_ota_staging_resume(&staging, &config.staging_backend, 1024U, 0U));
    fixture.fail_image_read = true;
    CHECK(!companion_u5_ota_staging_write(&staging, 0U, expected, 16U));
    CHECK(staging.faulted && fixture.image_writes == 0U);
    fixture.fail_image_read = false;
    CHECK(companion_u5_ota_staging_resume(&staging, &config.staging_backend, 1024U, 0U));
    fixture.fail_image_write = true;
    CHECK(!companion_u5_ota_staging_write(&staging, 0U, expected, 16U));
    CHECK(staging.faulted && fixture.image_writes == 0U);
    fixture.fail_image_write = false;

    /* Final partial unit is padded once; identical replay does not program ECC again. */
    CHECK(companion_u5_ota_staging_resume(&staging, &config.staging_backend, 9U, 0U));
    CHECK(companion_u5_ota_staging_write(&staging, 0U, expected, 9U));
    CHECK(fixture.image_writes == 1U && staging.committed_bytes == 9U);
    for (size_t index = 9U; index < 16U; ++index) {
        CHECK(fixture.secondary[index] == UINT8_MAX);
    }
    CHECK(companion_u5_ota_staging_resume(&staging, &config.staging_backend, 9U, 0U));
    CHECK(companion_u5_ota_staging_write(&staging, 0U, expected, 9U));
    CHECK(fixture.image_writes == 1U);
    fixture.secondary[15] = 0U;
    CHECK(companion_u5_ota_staging_resume(&staging, &config.staging_backend, 9U, 0U));
    CHECK(!companion_u5_ota_staging_write(&staging, 0U, expected, 9U));
    CHECK(staging.faulted && fixture.image_writes == 1U);

    /* All-FF image units leave ECC erased and still advance logical progress. */
    CHECK(
        erase_image(&fixture, COMPANION_U5_OTA_SECONDARY_START, COMPANION_U5_OTA_FLASH_PAGE_BYTES));
    memset(expected, UINT8_MAX, 16U);
    CHECK(companion_u5_ota_staging_resume(&staging, &config.staging_backend, 16U, 0U));
    CHECK(companion_u5_ota_staging_write(&staging, 0U, expected, 16U));
    CHECK(staging.committed_bytes == 16U && fixture.image_writes == 1U);
    CHECK(!companion_u5_ota_staging_resume(&staging, &config.staging_backend, 1024U, 1U));

    /* START during recovery is deferred; suspension cancels both recovery and
     * pending BEGIN without touching Flash, even when power later recovers. */
    memset(&fixture, 0, sizeof(fixture));
    memset(fixture.journal, 0xff, sizeof(fixture.journal));
    fixture.power = fixture.safe = fixture.boot_valid = true;
    CHECK(companion_u5_cota_install_owner_init(&owner, &config));
    CHECK(companion_u5_cota_install_owner_bind_admission(&owner, 17U, &identity));
    CHECK(fixture.read_bytes == 0U);
    identity_wire("CIB1", 1U, &identity, request);
    CHECK(companion_u5_cota_install_owner_handle(&owner, 5U, 17U, request, 112U, response,
                                                 sizeof(response), &response_length, &flags));
    CHECK(flags == 1U && response[5] == 1U && owner.start_requested);
    CHECK(companion_u5_cota_install_owner_poll(&owner));
    const uint32_t scan_offset = owner.recovery.offset;
    CHECK(companion_u5_cota_install_owner_bind_admission(&owner, 17U, &identity));
    CHECK(owner.recovery.offset == scan_offset); /* repeat bind does not restart */
    companion_u5_cota_install_owner_suspend(&owner);
    const uint32_t suspended_reads = fixture.read_bytes;
    CHECK(companion_u5_cota_install_owner_poll(&owner));
    CHECK(!owner.admission_bound && !owner.start_requested &&
          fixture.read_bytes == suspended_reads);
    CHECK(fixture.journal_erases == 0U && fixture.image_erases == 0U);
    CHECK(companion_u5_cota_install_owner_bind_admission(&owner, 17U, &identity));
    CHECK(recover_owner(&owner, &fixture));
    CHECK(owner.state == COMPANION_U5_COTA_INSTALL_IDLE); /* old START discarded */
    CHECK(companion_u5_cota_install_owner_handle(&owner, 5U, 17U, request, 112U, response,
                                                 sizeof(response), &response_length, &flags));
    CHECK(owner.state == COMPANION_U5_COTA_INSTALL_BEGIN_PENDING);
    fixture.power = false;
    CHECK(companion_u5_cota_install_owner_poll(&owner));
    CHECK(fixture.journal_erases == 0U);
    companion_u5_cota_install_owner_suspend(&owner);
    fixture.power = true;
    CHECK(companion_u5_cota_install_owner_poll(&owner));
    CHECK(fixture.journal_erases == 0U);

    /* A fresh START received while scanning advances only after recovery ends. */
    CHECK(companion_u5_cota_install_owner_bind_admission(&owner, 17U, &identity));
    CHECK(companion_u5_cota_install_owner_handle(&owner, 5U, 17U, request, 112U, response,
                                                 sizeof(response), &response_length, &flags));
    CHECK(recover_owner(&owner, &fixture));
    CHECK(owner.state == COMPANION_U5_COTA_INSTALL_BEGIN_PENDING);
    CHECK(fixture.journal_erases == 0U && fixture.image_erases == 0U);
    CHECK(companion_u5_cota_install_owner_poll(&owner));
    CHECK(owner.state == COMPANION_U5_COTA_INSTALL_PREPARING);
    CHECK(fixture.journal_erases == 1U && fixture.image_erases == 0U);
    CHECK(companion_u5_cota_install_owner_poll(&owner));
    CHECK(fixture.image_erases == 1U);

    /* A trial journal must be reconciled against Primary boot facts. Secondary
     * may contain
     * the old image after a successful scratch swap. */
    {
        companion_u5_cota_image_identity_t trial_identity = identity;

        trial_identity.image_bytes = 16U;
        memset(trial_identity.image_sha256, 0x6b, sizeof(trial_identity.image_sha256));
        CHECK(seed_recovered_trial(&config, &fixture, &trial_identity, true));
        fixture.secondary[0] ^= 1U;
        fixture.fail_image_read = true;
        fixture.trial_boot_state = COMPANION_U5_COTA_TRIAL_BOOT_CANDIDATE_RUNNING;
        CHECK(companion_u5_cota_install_owner_init(&owner, &config));
        CHECK(companion_u5_cota_install_owner_bind_admission(&owner, 17U, &trial_identity));
        CHECK(recover_owner(&owner, &fixture));
        CHECK(owner.state == COMPANION_U5_COTA_INSTALL_TRIAL_ARMED && !owner.hash_initialized &&
              owner.candidate_boot_pending && owner.journal.trial_attempts == 0U);
        fixture.power = false;
        CHECK(companion_u5_cota_install_owner_poll(&owner));
        CHECK(owner.journal.trial_attempts == 0U && owner.candidate_boot_pending);
        fixture.power = true;
        CHECK(companion_u5_cota_install_owner_poll(&owner));
        CHECK(owner.journal.trial_attempts == 1U && owner.candidate_boot_recorded &&
              !owner.candidate_boot_pending);
        CHECK(companion_u5_cota_install_owner_poll(&owner));
        CHECK(owner.journal.trial_attempts == 1U);
        companion_u5_cota_install_owner_suspend(&owner);
        CHECK(companion_u5_cota_install_owner_bind_admission(&owner, 17U, &trial_identity));
        CHECK(recover_owner(&owner, &fixture));
        CHECK(!owner.candidate_boot_pending && owner.journal.trial_attempts == 1U);
        CHECK(companion_u5_cota_install_owner_poll(&owner));
        CHECK(owner.journal.trial_attempts == 1U);

        for (uint8_t attempt = 2U; attempt <= 3U; ++attempt) {
            CHECK(companion_u5_cota_install_owner_init(&owner, &config));
            CHECK(companion_u5_cota_install_owner_bind_admission(&owner, 17U, &trial_identity));
            CHECK(recover_owner(&owner, &fixture));
            CHECK(owner.candidate_boot_pending && owner.journal.trial_attempts == attempt - 1U);
            CHECK(companion_u5_cota_install_owner_poll(&owner));
            CHECK(owner.journal.trial_attempts == attempt);
        }
        CHECK(companion_u5_cota_install_owner_init(&owner, &config));
        CHECK(companion_u5_cota_install_owner_bind_admission(&owner, 17U, &trial_identity));
        CHECK(!recover_owner(&owner, &fixture));
        CHECK(owner.state == COMPANION_U5_COTA_INSTALL_FAULT);

        CHECK(seed_recovered_trial(&config, &fixture, &trial_identity, true));
        fixture.trial_boot_state = COMPANION_U5_COTA_TRIAL_BOOT_ROLLED_BACK;
        CHECK(companion_u5_cota_install_owner_init(&owner, &config));
        CHECK(companion_u5_cota_install_owner_bind_admission(&owner, 17U, &trial_identity));
        CHECK(!recover_owner(&owner, &fixture));
        CHECK(owner.state == COMPANION_U5_COTA_INSTALL_FAULT && !fixture.armed);

        CHECK(seed_recovered_trial(&config, &fixture, &trial_identity, false));
        fixture.trial_boot_state = COMPANION_U5_COTA_TRIAL_BOOT_PENDING_RESET;
        CHECK(companion_u5_cota_install_owner_init(&owner, &config));
        CHECK(companion_u5_cota_install_owner_bind_admission(&owner, 17U, &trial_identity));
        CHECK(recover_owner(&owner, &fixture));
        CHECK(owner.state == COMPANION_U5_COTA_INSTALL_TRIAL_ARMED &&
              !owner.candidate_boot_pending && owner.journal.trial_attempts == 0U);
        CHECK(companion_u5_cota_install_owner_poll(&owner));
        CHECK(owner.journal.trial_attempts == 0U);
        identity_wire("CIT1", 1U, &trial_identity, request);
        CHECK(companion_u5_cota_install_owner_handle(&owner, 8U, 17U, request, 112U, response,
                                                     sizeof(response), &response_length, &flags));
        CHECK(flags == 1U && !fixture.armed);

        CHECK(seed_recovered_trial(&config, &fixture, &trial_identity, true));
        fixture.trial_boot_state = COMPANION_U5_COTA_TRIAL_BOOT_INVALID;
        CHECK(companion_u5_cota_install_owner_init(&owner, &config));
        CHECK(companion_u5_cota_install_owner_bind_admission(&owner, 17U, &trial_identity));
        CHECK(!recover_owner(&owner, &fixture));
        CHECK(owner.state == COMPANION_U5_COTA_INSTALL_FAULT);
    }

    /* Startup recovery records a measured candidate without opening IMAGE
     * request authority.
     * Wrong identity, unavailable facts and replay stay closed. */
    {
        companion_u5_cota_install_recovery_t recovery;
        companion_u5_cota_image_identity_t trial_identity = identity;
        companion_u5_cota_image_identity_t wrong_identity;
        uint32_t writes;

        trial_identity.image_bytes = 16U;
        memset(trial_identity.image_sha256, 0x6b, sizeof(trial_identity.image_sha256));
        CHECK(seed_recovered_trial(&config, &fixture, &trial_identity, true));
        fixture.trial_boot_state = COMPANION_U5_COTA_TRIAL_BOOT_CANDIDATE_RUNNING;
        CHECK(companion_u5_cota_install_owner_init(&owner, &config));
        CHECK(companion_u5_cota_install_recovery_start(&owner.config.journal_storage, &recovery));
        for (unsigned step = 0U;
             recovery.result == COMPANION_U5_COTA_INSTALL_LOAD_PENDING && step < 6000U; ++step) {
            (void)companion_u5_cota_install_recovery_step(&recovery);
        }
        CHECK(recovery.result == COMPANION_U5_COTA_INSTALL_LOAD_VALID);
        wrong_identity = trial_identity;
        wrong_identity.image_sha256[0] ^= 1U;
        writes = fixture.journal_erases;
        CHECK(!companion_u5_cota_install_owner_record_measured_candidate_boot(
            &owner, &recovery, 17U, &wrong_identity));
        CHECK(!companion_u5_cota_install_owner_record_measured_candidate_boot(
            &owner, &recovery, 18U, &trial_identity));
        fixture.power = false;
        CHECK(!companion_u5_cota_install_owner_record_measured_candidate_boot(
            &owner, &recovery, 17U, &trial_identity));
        fixture.power = true;
        fixture.safe = false;
        CHECK(!companion_u5_cota_install_owner_record_measured_candidate_boot(
            &owner, &recovery, 17U, &trial_identity));
        CHECK(fixture.journal_erases == writes && recovery.selected.trial_attempts == 0U);
        fixture.safe = true;
        CHECK(companion_u5_cota_install_owner_record_measured_candidate_boot(&owner, &recovery, 17U,
                                                                             &trial_identity));
        CHECK(owner.candidate_boot_recorded && !owner.admission_bound &&
              recovery.selected.trial_attempts == 1U);
        CHECK(!companion_u5_cota_install_owner_record_measured_candidate_boot(
            &owner, &recovery, 17U, &trial_identity));
        CHECK(recovery.selected.trial_attempts == 1U);
        CHECK(companion_u5_cota_install_owner_bind_admission(&owner, 17U, &trial_identity));
        CHECK(recover_owner(&owner, &fixture));
        CHECK(!owner.candidate_boot_pending && owner.journal.trial_attempts == 1U);
    }

    puts("U5 COTA install owner: full-slot erase, reset/replay, Flash faults, hash/trial PASS");
    return 0;
}
