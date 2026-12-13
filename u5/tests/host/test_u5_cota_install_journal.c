#include "u5_cota_install_journal.h"
#include "u5_ota_partitions.h"
#include <stdio.h>
#include <string.h>
#define CHECK(c)                                                                                   \
    do {                                                                                           \
        if (!(c)) {                                                                                \
            fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c);                                        \
            return 1;                                                                              \
        }                                                                                          \
    } while (0)

typedef struct {
    uint8_t journal[COMPANION_U5_COTA_INSTALL_JOURNAL_BYTES];
    uint8_t image[COMPANION_U5_OTA_SECONDARY_BYTES];
    bool used[COMPANION_U5_COTA_INSTALL_JOURNAL_BYTES / 16U];
    uint32_t fail_read_offset;
    uint32_t fail_program_offset;
    uint32_t fail_program_bytes;
    uint32_t fail_erase_offset;
    uint32_t fail_erase_bytes;
    bool fail_image_read;
    unsigned erase_count;
    unsigned program_count;
    unsigned repeat_attempts;
    uint32_t read_bytes;
} fake_flash_t;
static fake_flash_t flash, backup;

static bool read_journal(void *context, uint32_t offset, uint8_t *bytes, size_t length) {
    fake_flash_t *f = context;
    if (offset == f->fail_read_offset || offset > sizeof(f->journal) ||
        length > sizeof(f->journal) - offset) {
        return false;
    }
    f->read_bytes += (uint32_t)length;
    memcpy(bytes, f->journal + offset, length);
    return true;
}
static bool erase_page(void *context, uint32_t offset) {
    fake_flash_t *f = context;
    if (offset % COMPANION_U5_OTA_FLASH_PAGE_BYTES != 0U ||
        offset > sizeof(f->journal) - COMPANION_U5_OTA_FLASH_PAGE_BYTES) {
        return false;
    }
    if (offset == f->fail_erase_offset) {
        memset(f->journal + offset, 0xff, f->fail_erase_bytes);
        memset(f->used + offset / 16U, 0, f->fail_erase_bytes / 16U * sizeof(bool));
        return false;
    }
    memset(f->journal + offset, 0xff, COMPANION_U5_OTA_FLASH_PAGE_BYTES);
    memset(f->used + offset / 16U, 0, COMPANION_U5_OTA_FLASH_PAGE_BYTES / 16U * sizeof(bool));
    ++f->erase_count;
    return true;
}
static bool program_journal(void *context, uint32_t offset, const uint8_t *bytes, size_t length) {
    fake_flash_t *f = context;
    if (offset % 16U != 0U || length % 16U != 0U || offset > sizeof(f->journal) ||
        length > sizeof(f->journal) - offset) {
        return false;
    }
    for (size_t i = 0U; i < length; i += 16U) {
        if (f->used[(offset + i) / 16U]) {
            ++f->repeat_attempts;
            return false;
        }
        f->used[(offset + i) / 16U] = true;
    }
    if (offset == f->fail_program_offset) {
        const size_t count = f->fail_program_bytes < length ? f->fail_program_bytes : length;
        memcpy(f->journal + offset, bytes, count);
        return false;
    }
    memcpy(f->journal + offset, bytes, length);
    ++f->program_count;
    return true;
}
static bool read_image(void *context, uint32_t offset, uint8_t *bytes, size_t length) {
    fake_flash_t *f = context;
    if (f->fail_image_read || offset > sizeof(f->image) || length > sizeof(f->image) - offset) {
        return false;
    }
    f->read_bytes += (uint32_t)length;
    memcpy(bytes, f->image + offset, length);
    return true;
}
static void init_flash(void) {
    memset(&flash, 0, sizeof(flash));
    memset(flash.journal, 0xff, sizeof(flash.journal));
    flash.fail_read_offset = flash.fail_program_offset = flash.fail_erase_offset = UINT32_MAX;
    for (size_t i = 0U; i < sizeof(flash.image); ++i) {
        flash.image[i] = (uint8_t)(i * 31U + 7U);
    }
}
static companion_u5_cota_install_storage_t storage(void) {
    return (companion_u5_cota_install_storage_t){.context = &flash,
                                                 .read = read_journal,
                                                 .erase_page = erase_page,
                                                 .program = program_journal,
                                                 .read_image = read_image};
}
static companion_u5_cota_image_identity_t identity(uint32_t size) {
    companion_u5_cota_image_identity_t id = {.image_bytes = size, .security_counter = 7U};
    memset(id.manifest_sha256, 0x11, 32U);
    memset(id.admission_sha256, 0x22, 32U);
    memset(id.image_sha256, 0x33, 32U);
    return id;
}
static bool progress(const companion_u5_cota_install_storage_t *s,
                     companion_u5_cota_install_journal_t *j, uint32_t count) {
    return companion_u5_cota_install_journal_commit_progress(
        s, j, j->committed_bytes + count,
        companion_u5_cota_install_crc32(flash.image + j->committed_bytes, count));
}

static unsigned bound_violations;
static uint32_t max_read_step;
static companion_u5_cota_install_load_result_t
load_checked(const companion_u5_cota_install_storage_t *s, companion_u5_cota_install_journal_t *j) {
    companion_u5_cota_install_recovery_t r;
    companion_u5_cota_install_load_result_t result;
    const unsigned erases = flash.erase_count;
    const unsigned programs = flash.program_count;
    const uint32_t before_start = flash.read_bytes;
    memset(j, 0, sizeof(*j));
    if (!companion_u5_cota_install_recovery_start(s, &r)) {
        return COMPANION_U5_COTA_INSTALL_LOAD_IO_ERROR;
    }
    if (flash.read_bytes != before_start) {
        ++bound_violations;
    }
    do {
        const uint32_t before = flash.read_bytes;
        result = companion_u5_cota_install_recovery_step(&r);
        const uint32_t read = flash.read_bytes - before;
        if (read > max_read_step) {
            max_read_step = read;
        }
        if (read > COMPANION_U5_COTA_INSTALL_RECOVERY_READ_BUDGET || flash.erase_count != erases ||
            flash.program_count != programs) {
            ++bound_violations;
        }
    } while (result == COMPANION_U5_COTA_INSTALL_LOAD_PENDING);
    const uint32_t terminal_reads = flash.read_bytes;
    if (companion_u5_cota_install_recovery_step(&r) != result ||
        flash.read_bytes != terminal_reads) {
        ++bound_violations;
    }
    if (result == COMPANION_U5_COTA_INSTALL_LOAD_VALID) {
        *j = r.selected;
    }
    return result;
}

int main(void) {
    companion_u5_cota_install_storage_t s = storage();
    companion_u5_cota_install_journal_t j, recovered, full_page;
    companion_u5_cota_image_identity_t id = identity(1017U);
    init_flash();
    CHECK(load_checked(&s, &j) == COMPANION_U5_COTA_INSTALL_LOAD_EMPTY);
    CHECK(companion_u5_cota_install_journal_layout_fits(COMPANION_U5_OTA_SECONDARY_BYTES));
    CHECK(!companion_u5_cota_install_journal_layout_fits(COMPANION_U5_OTA_SECONDARY_BYTES + 1U));
    CHECK(companion_u5_cota_install_journal_begin(&s, 17U, &id, &j));
    CHECK(companion_u5_cota_install_journal_begin(&s, 17U, &id, &recovered));
    CHECK(flash.erase_count == 1U);
    ++id.security_counter;
    CHECK(!companion_u5_cota_install_journal_begin(&s, 17U, &id, &recovered));
    --id.security_counter;
    CHECK(companion_u5_cota_install_journal_append(
        &s, &j, COMPANION_U5_COTA_INSTALL_RECORD_ERASE_READY, 0U, 0U));
    for (uint32_t i = 0U; i < 1008U; i += 16U) {
        CHECK(progress(&s, &j, 16U));
        CHECK(load_checked(&s, &recovered) == COMPANION_U5_COTA_INSTALL_LOAD_VALID);
        CHECK(recovered.committed_bytes == i + 16U);
    }
    CHECK(progress(&s, &j, 9U));
    CHECK(companion_u5_cota_install_journal_append(
        &s, &j, COMPANION_U5_COTA_INSTALL_RECORD_FINISHED, 1017U, 0U));
    flash.fail_image_read = true;
    CHECK(load_checked(&s, &recovered) == COMPANION_U5_COTA_INSTALL_LOAD_IO_ERROR);
    flash.fail_image_read = false;
    flash.image[0] ^= 1U;
    CHECK(load_checked(&s, &recovered) == COMPANION_U5_COTA_INSTALL_LOAD_CORRUPT);
    flash.image[0] ^= 1U;
    CHECK(companion_u5_cota_install_journal_append(
        &s, &j, COMPANION_U5_COTA_INSTALL_RECORD_TRIAL_PENDING, 1017U, 0U));
    CHECK(companion_u5_cota_install_journal_append(
        &s, &j, COMPANION_U5_COTA_INSTALL_RECORD_TRIAL_ARMED, 1017U, 0U));
    CHECK(load_checked(&s, &recovered) == COMPANION_U5_COTA_INSTALL_LOAD_VALID);
    CHECK(recovered.trial_armed && recovered.committed_bytes == 1017U &&
          recovered.trial_attempts == 0U);
    CHECK(flash.repeat_attempts == 0U);
    flash.fail_read_offset = COMPANION_U5_COTA_INSTALL_RECORD_OFFSET;
    CHECK(load_checked(&s, &recovered) == COMPANION_U5_COTA_INSTALL_LOAD_IO_ERROR);
    CHECK(!recovered.initialized);
    flash.fail_read_offset = UINT32_MAX;
    flash.fail_image_read = true;
    CHECK(load_checked(&s, &recovered) == COMPANION_U5_COTA_INSTALL_LOAD_VALID);
    flash.fail_image_read = false;
    flash.image[0] ^= 1U;
    CHECK(load_checked(&s, &recovered) == COMPANION_U5_COTA_INSTALL_LOAD_VALID);
    flash.image[0] ^= 1U;
    CHECK(!companion_u5_cota_install_journal_append(
        &s, &j, COMPANION_U5_COTA_INSTALL_RECORD_CANDIDATE_BOOT, 1U, 0U));
    CHECK(companion_u5_cota_install_journal_record_candidate_boot(&s, &j));
    CHECK(j.trial_attempts == 1U);
    CHECK(load_checked(&s, &recovered) == COMPANION_U5_COTA_INSTALL_LOAD_VALID);
    CHECK(recovered.trial_attempts == 1U);
    CHECK(companion_u5_cota_install_journal_record_candidate_boot(&s, &recovered));
    CHECK(recovered.trial_attempts == 2U && recovered.generation == j.generation + 1U);
    CHECK(load_checked(&s, &recovered) == COMPANION_U5_COTA_INSTALL_LOAD_VALID);
    CHECK(recovered.trial_attempts == 2U);
    CHECK(companion_u5_cota_install_journal_record_candidate_boot(&s, &recovered));
    CHECK(load_checked(&s, &recovered) == COMPANION_U5_COTA_INSTALL_LOAD_VALID);
    CHECK(recovered.trial_attempts == 3U &&
          !companion_u5_cota_install_journal_record_candidate_boot(&s, &recovered));
    flash.journal[recovered.next_record_offset - 4U] ^= 1U;
    CHECK(load_checked(&s, &recovered) == COMPANION_U5_COTA_INSTALL_LOAD_CORRUPT);

    /* A torn active boot record cannot manufacture an attempt. */
    for (uint32_t cut = 0U; cut <= 16U; ++cut) {
        init_flash();
        id = identity(16U);
        CHECK(companion_u5_cota_install_journal_begin(&s, 31U, &id, &j));
        CHECK(companion_u5_cota_install_journal_append(
            &s, &j, COMPANION_U5_COTA_INSTALL_RECORD_ERASE_READY, 0U, 0U));
        CHECK(progress(&s, &j, 16U));
        CHECK(companion_u5_cota_install_journal_append(
            &s, &j, COMPANION_U5_COTA_INSTALL_RECORD_FINISHED, 16U, 0U));
        CHECK(companion_u5_cota_install_journal_append(
            &s, &j, COMPANION_U5_COTA_INSTALL_RECORD_TRIAL_PENDING, 16U, 0U));
        flash.fail_program_offset = j.next_record_offset;
        flash.fail_program_bytes = cut;
        CHECK(!companion_u5_cota_install_journal_record_candidate_boot(&s, &j));
        flash.fail_program_offset = UINT32_MAX;
        if (cut == 0U || cut == 16U) {
            CHECK(load_checked(&s, &recovered) == COMPANION_U5_COTA_INSTALL_LOAD_VALID);
            CHECK(recovered.trial_attempts == (cut == 0U ? 0U : 1U));
        } else {
            CHECK(load_checked(&s, &recovered) == COMPANION_U5_COTA_INSTALL_LOAD_CORRUPT);
        }
    }

    /* A torn rotation while adding attempt two must retain the committed
     * first attempt and allow a fresh-page retry after recovery. */
    init_flash();
    id = identity(16U);
    CHECK(companion_u5_cota_install_journal_begin(&s, 33U, &id, &j));
    CHECK(companion_u5_cota_install_journal_append(
        &s, &j, COMPANION_U5_COTA_INSTALL_RECORD_ERASE_READY, 0U, 0U));
    CHECK(progress(&s, &j, 16U));
    CHECK(companion_u5_cota_install_journal_append(
        &s, &j, COMPANION_U5_COTA_INSTALL_RECORD_FINISHED, 16U, 0U));
    CHECK(companion_u5_cota_install_journal_append(
        &s, &j, COMPANION_U5_COTA_INSTALL_RECORD_TRIAL_PENDING, 16U, 0U));
    CHECK(companion_u5_cota_install_journal_record_candidate_boot(&s, &j));
    CHECK(load_checked(&s, &full_page) == COMPANION_U5_COTA_INSTALL_LOAD_VALID);
    CHECK(full_page.trial_attempts == 1U && full_page.rotate_before_append);
    backup = flash;
    const uint32_t next_page =
        (full_page.page_offset + COMPANION_U5_OTA_FLASH_PAGE_BYTES) %
        COMPANION_U5_COTA_INSTALL_JOURNAL_BYTES;
    const uint32_t rotation_stages[] = {COMPANION_U5_COTA_INSTALL_SNAPSHOT_OFFSET,
                                        COMPANION_U5_COTA_INSTALL_COMMIT_OFFSET};
    for (size_t stage = 0U; stage < sizeof(rotation_stages) / sizeof(rotation_stages[0]); ++stage) {
        for (uint32_t cut = 0U; cut <= 16U; ++cut) {
            flash = backup;
            recovered = full_page;
            flash.fail_program_offset = next_page + rotation_stages[stage];
            flash.fail_program_bytes = cut;
            CHECK(!companion_u5_cota_install_journal_record_candidate_boot(&s, &recovered));
            flash.fail_program_offset = UINT32_MAX;
            CHECK(load_checked(&s, &recovered) == COMPANION_U5_COTA_INSTALL_LOAD_VALID);
            CHECK(recovered.trial_attempts == 1U);
            CHECK(companion_u5_cota_install_journal_record_candidate_boot(&s, &recovered));
            CHECK(recovered.trial_attempts == 2U && flash.repeat_attempts == 0U);
        }
    }

    /* Full image at smallest wire chunk: more than 100 rotations, including
     * reuse of previously programmed pages. Reload at each page boundary. */
    init_flash();
    id = identity(COMPANION_U5_OTA_SECONDARY_BYTES);
    CHECK(companion_u5_cota_install_journal_begin(&s, 19U, &id, &j));
    CHECK(companion_u5_cota_install_journal_append(
        &s, &j, COMPANION_U5_COTA_INSTALL_RECORD_ERASE_READY, 0U, 0U));
    for (uint32_t offset = 0U; offset < id.image_bytes; offset += 16U) {
        const uint32_t generation = j.generation;
        CHECK(progress(&s, &j, 16U));
        if (generation != j.generation) {
            CHECK(load_checked(&s, &recovered) == COMPANION_U5_COTA_INSTALL_LOAD_VALID);
            CHECK(recovered.committed_bytes == offset + 16U &&
                  recovered.generation == j.generation);
        }
        if (j.generation == 6U && j.next_record_offset == COMPANION_U5_COTA_INSTALL_JOURNAL_BYTES) {
            backup = flash;
            full_page = j;
        }
    }
    CHECK(j.generation > 100U && flash.repeat_attempts == 0U);
    printf("Full image: %u bytes, %u generations, %u erases, %u repeat attempts\n", id.image_bytes,
           j.generation, flash.erase_count, flash.repeat_attempts);
    CHECK(load_checked(&s, &recovered) == COMPANION_U5_COTA_INSTALL_LOAD_VALID);
    CHECK(recovered.committed_bytes == id.image_bytes);

    /* Cut power while erasing a reused page, or during every byte boundary of
     * the replacement header/snapshot/commit. The old full page must survive. */
    const uint32_t stages[] = {0U, COMPANION_U5_COTA_INSTALL_SNAPSHOT_OFFSET,
                               COMPANION_U5_COTA_INSTALL_COMMIT_OFFSET};
    for (size_t stage = 0U; stage < sizeof(stages) / sizeof(stages[0]); ++stage) {
        const uint32_t limit = stage == 0U ? COMPANION_U5_COTA_INSTALL_HEADER_BYTES : 16U;
        for (uint32_t cut = 0U; cut <= limit; ++cut) {
            flash = backup;
            j = full_page;
            flash.fail_program_offset = stages[stage];
            flash.fail_program_bytes = cut;
            CHECK(!progress(&s, &j, 16U));
            flash.fail_program_offset = UINT32_MAX;
            CHECK(load_checked(&s, &recovered) == COMPANION_U5_COTA_INSTALL_LOAD_VALID);
            CHECK(recovered.committed_bytes == full_page.committed_bytes);
            CHECK(progress(&s, &recovered, 16U));
            CHECK(flash.repeat_attempts == 0U);
        }
    }
    const uint32_t erase_cuts[] = {0U, 16U, 128U, 4096U, 8192U};
    for (size_t i = 0U; i < sizeof(erase_cuts) / sizeof(erase_cuts[0]); ++i) {
        flash = backup;
        j = full_page;
        flash.fail_erase_offset = 0U;
        flash.fail_erase_bytes = erase_cuts[i];
        CHECK(!progress(&s, &j, 16U));
        flash.fail_erase_offset = UINT32_MAX;
        CHECK(load_checked(&s, &recovered) == COMPANION_U5_COTA_INSTALL_LOAD_VALID);
        CHECK(recovered.committed_bytes == full_page.committed_bytes);
        CHECK(progress(&s, &recovered, 16U));
    }
    flash = backup;
    j = full_page;
    CHECK(progress(&s, &j, 16U));
    flash.image[16] ^= 1U; /* bytes preceding the current page snapshot */
    CHECK(load_checked(&s, &recovered) == COMPANION_U5_COTA_INSTALL_LOAD_CORRUPT);

    /* Torn active records must never acknowledge progress or be silently erased. */
    for (uint32_t cut = 0U; cut <= 16U; ++cut) {
        init_flash();
        id = identity(1024U);
        CHECK(companion_u5_cota_install_journal_begin(&s, 21U, &id, &j));
        CHECK(companion_u5_cota_install_journal_append(
            &s, &j, COMPANION_U5_COTA_INSTALL_RECORD_ERASE_READY, 0U, 0U));
        flash.fail_program_offset = j.next_record_offset;
        flash.fail_program_bytes = cut;
        CHECK(!progress(&s, &j, 16U));
        CHECK(j.committed_bytes == 0U);
        flash.fail_program_offset = UINT32_MAX;
        if (cut == 0U || cut == 16U) {
            CHECK(load_checked(&s, &recovered) == COMPANION_U5_COTA_INSTALL_LOAD_VALID);
            CHECK(recovered.committed_bytes == (cut == 0U ? 0U : 16U));
            CHECK(progress(&s, &recovered, 16U));
            CHECK(flash.repeat_attempts == 0U && recovered.generation == 2U);
        } else {
            CHECK(load_checked(&s, &recovered) == COMPANION_U5_COTA_INSTALL_LOAD_CORRUPT);
            CHECK(!companion_u5_cota_install_journal_begin(&s, 21U, &id, &recovered));
            CHECK(flash.erase_count == 1U);
        }
    }
    /* Final control records must rotate a full page without changing identity. */
    init_flash();
    id = identity(8016U);
    CHECK(companion_u5_cota_install_journal_begin(&s, 25U, &id, &j));
    CHECK(companion_u5_cota_install_journal_append(
        &s, &j, COMPANION_U5_COTA_INSTALL_RECORD_ERASE_READY, 0U, 0U));
    for (uint32_t i = 0U; i < id.image_bytes; i += 16U) {
        CHECK(progress(&s, &j, 16U));
    }
    CHECK(j.next_record_offset == COMPANION_U5_OTA_FLASH_PAGE_BYTES);
    CHECK(companion_u5_cota_install_journal_append(
        &s, &j, COMPANION_U5_COTA_INSTALL_RECORD_FINISHED, id.image_bytes, 0U));
    CHECK(j.generation == 2U);
    CHECK(companion_u5_cota_install_journal_append(
        &s, &j, COMPANION_U5_COTA_INSTALL_RECORD_TRIAL_PENDING, id.image_bytes, 0U));
    CHECK(companion_u5_cota_install_journal_append(
        &s, &j, COMPANION_U5_COTA_INSTALL_RECORD_TRIAL_ARMED, id.image_bytes, 0U));
    CHECK(load_checked(&s, &recovered) == COMPANION_U5_COTA_INSTALL_LOAD_VALID);
    CHECK(recovered.trial_armed && recovered.committed_bytes == id.image_bytes);
    CHECK(flash.repeat_attempts == 0U);
    for (uint8_t version = 1U; version <= 2U; ++version) {
        init_flash();
        CHECK(companion_u5_cota_install_journal_begin(&s, 23U, &id, &j));
        flash.journal[4] = version;
        CHECK(load_checked(&s, &recovered) == COMPANION_U5_COTA_INSTALL_LOAD_UNSUPPORTED);
        CHECK(!companion_u5_cota_install_journal_begin(&s, 23U, &id, &recovered));
        CHECK(flash.erase_count == 1U);
    }
    init_flash();
    flash.journal[COMPANION_U5_COTA_INSTALL_RECORD_OFFSET] = 0U;
    CHECK(load_checked(&s, &recovered) == COMPANION_U5_COTA_INSTALL_LOAD_CORRUPT);
    /* Maximum wire chunk exercises the combined journal + image read ceiling. */
    init_flash();
    id = identity(992U);
    CHECK(companion_u5_cota_install_journal_begin(&s, 27U, &id, &j));
    CHECK(companion_u5_cota_install_journal_append(
        &s, &j, COMPANION_U5_COTA_INSTALL_RECORD_ERASE_READY, 0U, 0U));
    CHECK(progress(&s, &j, 496U));
    CHECK(progress(&s, &j, 496U));
    CHECK(load_checked(&s, &recovered) == COMPANION_U5_COTA_INSTALL_LOAD_VALID);
    CHECK(recovered.committed_bytes == 992U);
    CHECK(max_read_step <= COMPANION_U5_COTA_INSTALL_RECOVERY_READ_BUDGET);
    CHECK(bound_violations == 0U);
    printf("Bounded recovery: max read per step=%u bytes, zero writes and zero bound violations\n",
           max_read_step);
    puts("U5 COTA journal v3: candidate boot count, post-swap recovery, power cuts, CRC and legacy "
         "rejection PASS");
    return 0;
}
