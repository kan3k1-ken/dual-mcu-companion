#include "u5_cota_rollback_owner.h"
#include "u5_ota_partitions.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <tinycrypt/constants.h>
#include <tinycrypt/sha256.h>

typedef struct {
    companion_u5_cota_rollback_owner_t owner;
    companion_u5_cota_admission_storage_t admission;
    companion_u5_cota_install_storage_t install;
    companion_u5_cota_image_identity_t identity;
    companion_u5_cota_snapshot_t local, peer;
    companion_u5_cota_health_t health;
    uint8_t records[2][512], journal[COMPANION_U5_COTA_INSTALL_JOURNAL_BYTES];
    uint8_t body[U5_COTA_ADMIT_BODY_BYTES], image[16];
    unsigned writes, read_bytes, boot_steps;
    bool physical, release, evidence_available, io_fail, boot_fail;
} fixture_t;

static void put32(uint8_t *bytes, uint32_t value) {
    for (unsigned index = 0U; index < 4U; ++index) {
        bytes[index] = (uint8_t)(value >> (8U * index));
    }
}
static bool admission_read(void *context, uint8_t slot, uint8_t *bytes, size_t size) {
    fixture_t *f = context;
    assert(slot < 2U && size == 512U);
    if (f->io_fail)
        return false;
    memcpy(bytes, f->records[slot], size);
    return true;
}
static bool admission_erase(void *context, uint8_t slot) {
    fixture_t *f = context;
    memset(f->records[slot], UINT8_MAX, 512U);
    ++f->writes;
    return true;
}
static bool admission_program(void *context, uint8_t slot, const uint8_t *bytes, size_t size) {
    fixture_t *f = context;
    memcpy(f->records[slot], bytes, size);
    ++f->writes;
    return true;
}
static bool journal_read(void *context, uint32_t offset, uint8_t *bytes, size_t size) {
    fixture_t *f = context;
    assert(offset <= sizeof(f->journal) && size <= sizeof(f->journal) - offset);
    f->read_bytes += (unsigned)size;
    if (f->io_fail)
        return false;
    memcpy(bytes, f->journal + offset, size);
    return true;
}
static bool journal_erase(void *context, uint32_t offset) {
    fixture_t *f = context;
    assert(offset % COMPANION_U5_OTA_FLASH_PAGE_BYTES == 0U);
    memset(f->journal + offset, UINT8_MAX, COMPANION_U5_OTA_FLASH_PAGE_BYTES);
    ++f->writes;
    return true;
}
static bool journal_program(void *context, uint32_t offset, const uint8_t *bytes, size_t size) {
    fixture_t *f = context;
    for (size_t index = 0U; index < size; ++index)
        assert(f->journal[offset + index] == UINT8_MAX);
    memcpy(f->journal + offset, bytes, size);
    ++f->writes;
    return true;
}
static bool image_read(void *context, uint32_t offset, uint8_t *bytes, size_t size) {
    fixture_t *f = context;
    assert(offset <= sizeof(f->image) && size <= sizeof(f->image) - offset);
    memcpy(bytes, f->image + offset, size);
    return true;
}
static bool read_evidence(void *context, uint32_t transaction, uint32_t now_ms,
                          companion_u5_cota_decision_evidence_t *evidence) {
    fixture_t *f = context;
    assert(transaction == 7U && now_ms != 0U);
    if (!f->evidence_available)
        return false;
    memset(evidence, 0, sizeof(*evidence));
    evidence->local_snapshot = &f->local;
    evidence->peer_snapshot = &f->peer;
    evidence->local_health = &f->health;
    memset(evidence->session, 0x38, sizeof(evidence->session));
    evidence->peer_received_at_ms = 1000U;
    evidence->peer_snapshot_sequence = 2U;
    evidence->outbound_sequence = 2U;
    evidence->peer_response_matched = true;
    evidence->physical_binding_verified = f->physical;
    evidence->release_security_verified = f->release;
    evidence->stable_power_verified =
        (f->health.healthy_mask & COMPANION_U5_COTA_HEALTH_POWER) != 0U;
    evidence->motion_safe = (f->health.healthy_mask & COMPANION_U5_COTA_HEALTH_MOTION) != 0U;
    evidence->usb_board_write_permitted =
        f->health.healthy_mask == COMPANION_U5_COTA_HEALTH_FACT_MASK;
    return true;
}
static companion_u5_cota_image_error_t boot_read(void *context, const uint8_t *body, bool source,
                                                 bool advance) {
    fixture_t *f = context;
    assert(memcmp(body, f->body, sizeof(f->body)) == 0);
    if (f->boot_fail)
        return COMPANION_U5_COTA_IMAGE_ERROR_BOOT_IMAGE;
    if (advance)
        ++f->boot_steps;
    return source || f->boot_steps >= 4U ? (companion_u5_cota_image_error_t)0
                                         : COMPANION_U5_COTA_IMAGE_ERROR_BUSY;
}

static void setup(fixture_t *f, bool source, unsigned attempts) {
    static const size_t hashes[] = {12U, 44U, 80U, 112U, 144U, 176U, 208U};
    static const uint8_t domain[] = "COTA-ADMISSION-V1";
    companion_u5_cota_admission_state_t admission;
    companion_u5_cota_install_journal_t journal;
    struct tc_sha256_state_struct sha;
    memset(f, 0, sizeof(*f));
    memset(f->records, UINT8_MAX, sizeof(f->records));
    memset(f->journal, UINT8_MAX, sizeof(f->journal));
    memset(f->image, 0x85, sizeof(f->image));
    memcpy(f->body, "CJD1", 4U);
    put32(f->body + 4U, 7U);
    put32(f->body + 8U, 9000U);
    put32(f->body + 76U, 3U);
    for (unsigned index = 0U; index < 7U; ++index)
        memset(f->body + hashes[index], (int)index + 1, 32U);
    put32(f->body + 240U, 5U);
    put32(f->body + 244U, 5U);
    put32(f->body + 248U, 5U);
    put32(f->body + 252U, 5U);
    put32(f->body + 256U, 6U);
    put32(f->body + 260U, 7U);
    f->identity.image_bytes = sizeof(f->image);
    f->identity.security_counter = 6U;
    memcpy(f->identity.manifest_sha256, f->body + 44U, 32U);
    memcpy(f->identity.image_sha256, f->body + 176U, 32U);
    assert(tc_sha256_init(&sha) == TC_CRYPTO_SUCCESS &&
           tc_sha256_update(&sha, domain, sizeof(domain)) == TC_CRYPTO_SUCCESS &&
           tc_sha256_update(&sha, f->body, sizeof(f->body)) == TC_CRYPTO_SUCCESS &&
           tc_sha256_final(f->identity.admission_sha256, &sha) == TC_CRYPTO_SUCCESS);
    f->admission = (companion_u5_cota_admission_storage_t){.context = f,
                                                           .read = admission_read,
                                                           .erase = admission_erase,
                                                           .program = admission_program};
    f->install = (companion_u5_cota_install_storage_t){.context = f,
                                                       .read = journal_read,
                                                       .erase_page = journal_erase,
                                                       .program = journal_program,
                                                       .read_image = image_read};
    assert(
        companion_u5_cota_admission_write_with_baseline(&f->admission, f->body, 0xffU, &admission));
    assert(companion_u5_cota_install_journal_begin(&f->install, 7U, &f->identity, &journal));
    assert(companion_u5_cota_install_journal_append(
        &f->install, &journal, COMPANION_U5_COTA_INSTALL_RECORD_ERASE_READY, 0U, 0U));
    assert(companion_u5_cota_install_journal_commit_progress(
        &f->install, &journal, 16U, companion_u5_cota_install_crc32(f->image, 16U)));
    assert(companion_u5_cota_install_journal_append(
        &f->install, &journal, COMPANION_U5_COTA_INSTALL_RECORD_FINISHED, 16U, 0U));
    assert(companion_u5_cota_install_journal_append(
        &f->install, &journal, COMPANION_U5_COTA_INSTALL_RECORD_TRIAL_PENDING, 16U, 0U));
    /* A cut after TEST metadata but before ARMED still has durable authority. */
    for (unsigned index = 0U; index < attempts; ++index)
        assert(companion_u5_cota_install_journal_record_candidate_boot(&f->install, &journal));
    f->local =
        (companion_u5_cota_snapshot_t){.flags = COMPANION_U5_COTA_SNAPSHOT_FLAG_VALID |
                                                COMPANION_U5_COTA_SNAPSHOT_FLAG_TRUST_PRESENT |
                                                COMPANION_U5_COTA_SNAPSHOT_FLAG_ACTIVE,
                                       .security_counter = source ? 5U : 6U,
                                       .rollback_floor = 5U,
                                       .trust_epoch = 3U,
                                       .active_transaction = 7U,
                                       .observed_timestamp_ms = 1000U,
                                       .candidate_running = !source,
                                       .trial_attempts = source ? 0U : (uint8_t)attempts};
    f->local.flags |= source ? COMPANION_U5_COTA_SNAPSHOT_FLAG_CONFIRMED
                             : COMPANION_U5_COTA_SNAPSHOT_FLAG_CANDIDATE_RUNNING;
    memcpy(f->local.image_sha256, f->body + (source ? 112U : 176U), 32U);
    memcpy(f->local.trust_sha256, f->body + 80U, 32U);
    memcpy(f->local.active_package_sha256, f->body + 12U, 32U);
    strcpy(f->local.hardware, "STM32U575");
    strcpy(f->local.version, source ? "u5-source" : "u5-candidate");
    f->peer = f->local;
    f->peer.security_counter = 7U;
    f->peer.candidate_running = true;
    f->peer.trial_attempts = 1U;
    f->peer.flags = (f->peer.flags & ~COMPANION_U5_COTA_SNAPSHOT_FLAG_CONFIRMED) |
                    COMPANION_U5_COTA_SNAPSHOT_FLAG_CANDIDATE_RUNNING;
    memcpy(f->peer.image_sha256, f->body + 208U, 32U);
    strcpy(f->peer.hardware, "ESP32-S3-N16R8");
    strcpy(f->peer.version, "s3-candidate");
    f->health = (companion_u5_cota_health_t){.valid_mask = COMPANION_U5_COTA_HEALTH_FACT_MASK,
                                             .healthy_mask = COMPANION_U5_COTA_HEALTH_FACT_MASK,
                                             .observed_at_ms = 1000U,
                                             .security_counter = f->local.security_counter,
                                             .rollback_floor = 5U};
    memcpy(f->health.image_sha256, f->local.image_sha256, 32U);
    memcpy(f->health.package_sha256, f->body + 12U, 32U);
    f->physical = f->release = f->evidence_available = true;
    const companion_u5_cota_rollback_owner_config_t config = {.admission_storage = f->admission,
                                                              .install_storage = f->install,
                                                              .read_evidence = read_evidence,
                                                              .evidence_context = f,
                                                              .read_boot = boot_read,
                                                              .boot_context = f};
    assert(companion_u5_cota_rollback_owner_init(&f->owner, &config));
    f->writes = 0U;
}
static companion_u5_cota_image_error_t prepare(fixture_t *f, uint32_t now_ms, uint8_t *state) {
    return companion_u5_cota_rollback_owner_prepare(&f->owner, 7U, now_ms, &f->identity, state);
}
static void ready(fixture_t *f, uint8_t expected) {
    uint8_t state = 0U;
    assert(prepare(f, 1000U, &state) == COMPANION_U5_COTA_IMAGE_ERROR_BUSY);
    for (unsigned step = 0U; step < 400U; ++step) {
        f->read_bytes = 0U;
        companion_u5_cota_rollback_owner_poll(&f->owner);
        assert(f->read_bytes <= 512U);
        companion_u5_cota_image_error_t error = prepare(f, 1000U, &state);
        assert(error == 0 || error == COMPANION_U5_COTA_IMAGE_ERROR_BUSY);
        if (error == 0) {
            assert(state == expected && f->writes == 0U);
            return;
        }
    }
    assert(false);
}
static bool authorize(void *context, const uint8_t *body,
                      const companion_u5_cota_admission_state_t *current) {
    (void)context;
    return body != NULL && current != NULL && current->initialized;
}
static void test_actual_journal_recovery_and_failures(void) {
    fixture_t f;
    uint8_t state;
    setup(&f, false, 1U);
    ready(&f, 1U);
    assert(prepare(&f, 1000U, &state) == 0 && state == 1U && f.writes == 0U);
    f.journal[f.owner.recovery.selected.next_record_offset] = 0U;
    assert(prepare(&f, 1000U, &state) == COMPANION_U5_COTA_IMAGE_ERROR_DURABILITY && state == 0U);
    setup(&f, false, 1U);
    f.journal[124U] ^= 1U;
    assert(prepare(&f, 1000U, &state) == COMPANION_U5_COTA_IMAGE_ERROR_BUSY);
    for (unsigned step = 0U; step < 300U; ++step)
        companion_u5_cota_rollback_owner_poll(&f.owner);
    assert(prepare(&f, 1000U, &state) == COMPANION_U5_COTA_IMAGE_ERROR_DURABILITY);
    setup(&f, false, 1U);
    ready(&f, 1U);
    f.io_fail = true;
    assert(prepare(&f, 1000U, &state) == COMPANION_U5_COTA_IMAGE_ERROR_UNAVAILABLE);
    setup(&f, false, 3U);
    ready(&f, 1U);
    companion_u5_cota_rollback_owner_invalidate(&f.owner);
    assert(!f.owner.active);
    ready(&f, 1U);
    setup(&f, true, 1U);
    ready(&f, 2U);
    f.local.image_sha256[0] ^= 1U;
    assert(prepare(&f, 1000U, &state) == COMPANION_U5_COTA_IMAGE_ERROR_BINDING);
}
static void test_revalidation_denies_changed_authority(void) {
    for (unsigned mode = 0U; mode < 16U; ++mode) {
        fixture_t f;
        uint8_t state;
        setup(&f, false, 1U);
        ready(&f, 1U);
        switch (mode) {
        case 0U:
            f.physical = false;
            break;
        case 1U:
            f.release = false;
            break;
        case 2U:
            f.evidence_available = false;
            break;
        case 3U:
            f.health.healthy_mask &=
                ~(COMPANION_COTA_USB_BOARD_ONLY ? COMPANION_U5_COTA_HEALTH_UI
                                                : COMPANION_U5_COTA_HEALTH_POWER);
            break;
        case 4U:
            f.health.healthy_mask &=
                ~(COMPANION_COTA_USB_BOARD_ONLY ? COMPANION_U5_COTA_HEALTH_LINK
                                                : COMPANION_U5_COTA_HEALTH_MOTION);
            break;
        case 5U:
            f.local.rollback_floor = 6U;
            break;
        case 6U:
            f.peer.rollback_floor = 6U;
            break;
        case 7U:
            f.peer.image_sha256[0] ^= 1U;
            break;
        case 8U:
            f.local.trial_attempts = 2U;
            break;
        case 9U:
            f.health.image_sha256[0] ^= 1U;
            break;
        case 10U:
            f.boot_fail = true;
            break;
        case 11U:
            f.identity.admission_sha256[0] ^= 1U;
            break;
        case 12U:
            f.peer.flags |= COMPANION_U5_COTA_SNAPSHOT_FLAG_DECISION_PRESENT;
            memset(f.peer.durable_decision_sha256, 0x58, 32U);
            break;
        case 13U:
            f.peer.flags &= ~COMPANION_U5_COTA_SNAPSHOT_FLAG_CANDIDATE_RUNNING;
            f.peer.flags |= COMPANION_U5_COTA_SNAPSHOT_FLAG_CONFIRMED;
            f.peer.candidate_running = false;
            f.peer.trial_attempts = 0U;
            break;
        case 14U:
            f.health.observed_at_ms = 3001U;
            break;
        default: {
            companion_u5_cota_admission_state_t selected;
            assert(companion_u5_cota_admission_write_decision(&f.admission, f.body, authorize, NULL,
                                                              &selected));
            break;
        }
        }
        assert(prepare(&f, 1000U, &state) != 0 && state == 0U);
    }
    fixture_t f;
    uint8_t state;
    setup(&f, false, 1U);
    ready(&f, 1U);
    assert(prepare(&f, 3001U, &state) == COMPANION_U5_COTA_IMAGE_ERROR_UNAVAILABLE);
    assert(prepare(&f, 999U, &state) == COMPANION_U5_COTA_IMAGE_ERROR_UNAVAILABLE);
    assert(f.writes == 0U);
}
int main(void) {
    test_actual_journal_recovery_and_failures();
    test_revalidation_denies_changed_authority();
    printf("U5 paired rollback: actual durable trial recovery, exact source, bounded reads and "
           "authority loss PASS; owner=%zu\n",
           sizeof(companion_u5_cota_rollback_owner_t));
    return 0;
}
