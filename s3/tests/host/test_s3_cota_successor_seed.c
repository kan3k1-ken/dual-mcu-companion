#include "joint_ota_nvs.h"
#include "cota_successor_boot.h"
#include "s3_cota_candidate_boot_nvs.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

enum {
    PREDECESSOR,
    SUCCESSOR,
    MEASURED_BOOT,
    NAMESPACES,
    SLOT_BYTES = COMPANION_JOINT_OTA_JOURNAL_BYTES,
    MAX_SLOT_BYTES = COMPANION_S3_COTA_CANDIDATE_BOOT_RECORD_BYTES
};
typedef enum { NO_CUT, CUT_BEFORE_COMMIT, CUT_AFTER_COMMIT, LOSE_READBACK } cut_t;

static uint8_t durable[NAMESPACES][2][MAX_SLOT_BYTES];
static bool present[NAMESPACES][2];
static uint8_t pending[MAX_SLOT_BYTES];
static bool waiting, lose_readback;
static size_t pending_ns, pending_slot;
static unsigned writes, auth_calls, deny_from, rw_opens, predecessor_opens, fail_read_in;
static cut_t cut;
static unsigned cut_skip;
static size_t cut_ns = SUCCESSOR;
static size_t readback_failure_ns = SUCCESSOR;

static size_t slot_for(size_t ns, const char *key) {
    if (ns == MEASURED_BOOT) {
        assert(strcmp(key, "boot0") == 0 || strcmp(key, "boot1") == 0);
        return strcmp(key, "boot0") == 0 ? 0U : 1U;
    }
    assert(strcmp(key, "journal0") == 0 || strcmp(key, "journal1") == 0);
    return strcmp(key, "journal0") == 0 ? 0U : 1U;
}

esp_err_t nvs_open(const char *name, int mode, nvs_handle_t *handle) {
    assert(strcmp(name, "joint_ota") == 0 || strcmp(name, "cota_successor") == 0 ||
           strcmp(name, "cota_boot") == 0);
    const size_t ns = strcmp(name, "cota_boot") == 0
                          ? MEASURED_BOOT
                          : (strcmp(name, "joint_ota") == 0 ? PREDECESSOR : SUCCESSOR);
    rw_opens += mode == NVS_READWRITE;
    predecessor_opens += ns == PREDECESSOR;
    if (mode == NVS_READONLY && !present[ns][0] && !present[ns][1]) {
        return ESP_ERR_NVS_NOT_FOUND;
    }
    *handle = (nvs_handle_t)ns + 1U;
    return ESP_OK;
}

void nvs_close(nvs_handle_t handle) {
    if (waiting && handle == pending_ns + 1U) {
        waiting = false;
    }
}

esp_err_t nvs_get_blob(nvs_handle_t handle, const char *key, void *out, size_t *bytes) {
    const size_t ns = handle - 1U;
    const size_t slot = slot_for(ns, key);
    assert(ns < NAMESPACES && *bytes == (ns == MEASURED_BOOT ? MAX_SLOT_BYTES : SLOT_BYTES));
    if (ns == SUCCESSOR && fail_read_in != 0U && --fail_read_in == 0U) {
        return ESP_ERR_FAIL;
    }
    if (lose_readback && ns == readback_failure_ns) {
        lose_readback = false;
        return ESP_ERR_FAIL;
    }
    if (!present[ns][slot]) {
        return ESP_ERR_NVS_NOT_FOUND;
    }
    memcpy(out, durable[ns][slot], *bytes);
    return ESP_OK;
}

esp_err_t nvs_set_blob(nvs_handle_t handle, const char *key, const void *in, size_t bytes) {
    assert(!waiting && ((handle == SUCCESSOR + 1U && bytes == SLOT_BYTES) ||
                        (handle == MEASURED_BOOT + 1U && bytes == MAX_SLOT_BYTES)));
    ++writes;
    waiting = true;
    pending_ns = handle - 1U;
    pending_slot = slot_for(pending_ns, key);
    memcpy(pending, in, bytes);
    return ESP_OK;
}

esp_err_t nvs_commit(nvs_handle_t handle) {
    assert(waiting && handle == pending_ns + 1U);
    waiting = false;
    cut_t failure = NO_CUT;
    if (pending_ns == cut_ns) {
        if (cut_skip == 0U) {
            failure = cut;
        } else {
            --cut_skip;
        }
    }
    if (failure == CUT_BEFORE_COMMIT) {
        return ESP_ERR_FAIL;
    }
    memcpy(durable[pending_ns][pending_slot], pending, sizeof(pending));
    present[pending_ns][pending_slot] = true;
    lose_readback = failure == LOSE_READBACK;
    readback_failure_ns = pending_ns;
    return failure == CUT_AFTER_COMMIT ? ESP_ERR_FAIL : ESP_OK;
}

static bool allowed(void *context) {
    assert(context == NULL);
    ++auth_calls;
    return deny_from == 0U || auth_calls < deny_from;
}

static companion_joint_ota_nvs_t cota_successor_joint_nvs;
static companion_joint_ota_t cota_successor_joint;
static struct {
    companion_s3_successor_boot_hint_t hint;
    companion_joint_ota_journal_snapshot_t trial;
    companion_cota_manifest_t manifest;
    uint8_t pending_boot_goal;
    bool record_window;
} cota_successor_boot;

static bool cota_successor_boot_record_allowed(void *context) {
    return cota_successor_boot.record_window && allowed(context);
}

#include "successor-boot-record.inc"

static companion_joint_ota_record_t candidate(uint32_t tx, uint8_t fill) {
    companion_joint_ota_record_t value = {.transaction_id = tx};
    memset(value.manifest_sha256, fill, sizeof(value.manifest_sha256));
    return value;
}

static companion_joint_ota_successor_seed_t reopen(const companion_joint_ota_record_t *expected,
                                                   bool must_exist,
                                                   companion_joint_ota_stage_t restored_stage) {
    companion_joint_ota_nvs_t journal = {0};
    companion_joint_ota_t owner = {0};
    const companion_joint_ota_successor_seed_t result = companion_joint_ota_nvs_seed_successor(
        &journal, &owner, expected, must_exist, allowed, NULL);
    if (result == COMPANION_JOINT_OTA_SUCCESSOR_REFUSED) {
        assert(!owner.initialized && !journal.initialized);
    } else {
        assert(owner.initialized && !owner.faulted && !owner.health_active);
        assert(owner.record.stage == restored_stage);
        assert(owner.record.transaction_id == expected->transaction_id);
        assert(owner.record.sequence ==
                   (restored_stage == COMPANION_JOINT_OTA_WAIT_POWER ? 1U : 0U) &&
               owner.record.s3_boots == 0U && owner.record.u5_boots == 0U);
        companion_joint_ota_nvs_close(&journal);
    }
    assert(!waiting);
    return result;
}

static companion_joint_ota_successor_seed_t seed_mode(const companion_joint_ota_record_t *expected,
                                                      bool must_exist) {
    return reopen(expected, must_exist, COMPANION_JOINT_OTA_VERIFIED);
}

static companion_joint_ota_successor_seed_t seed(const companion_joint_ota_record_t *expected) {
    return seed_mode(expected, false);
}

static void test_wait_power(const companion_joint_ota_record_t *expected) {
    for (cut_t failure = NO_CUT; failure <= LOSE_READBACK; ++failure) {
        memset(present[SUCCESSOR], 0, sizeof(present[SUCCESSOR]));
        writes = 0U;
        companion_joint_ota_nvs_t journal = {0};
        companion_joint_ota_t owner = {0};
        assert(companion_joint_ota_nvs_seed_successor(&journal, &owner, expected, false, allowed,
                                                      NULL) ==
               COMPANION_JOINT_OTA_SUCCESSOR_CREATED);
        companion_joint_ota_event_t event = {.transaction_id = expected->transaction_id,
                                             .sequence = 1U,
                                             .kind = COMPANION_JOINT_OTA_INSTALL,
                                             .u5_safe = true,
                                             .old_pair_verified = true,
                                             .s3_candidate_verified = true,
                                             .u5_candidate_verified = true};
        assert(!companion_joint_ota_step(&owner, &event) && writes == 1U);
        event.authorized = true;
        cut = failure;
        assert(companion_joint_ota_step(&owner, &event) == (failure == NO_CUT));
        companion_joint_ota_nvs_close(&journal);
        cut = NO_CUT;
        bool exists;
        assert(companion_joint_ota_nvs_probe_successor(expected, &exists) && exists);
        if (failure == CUT_BEFORE_COMMIT) {
            assert(seed_mode(expected, true) == COMPANION_JOINT_OTA_SUCCESSOR_RESTORED);
        } else {
            assert(seed(expected) == COMPANION_JOINT_OTA_SUCCESSOR_REFUSED);
            assert(reopen(expected, true, COMPANION_JOINT_OTA_WAIT_POWER) ==
                   COMPANION_JOINT_OTA_SUCCESSOR_RESTORED);
        }
        assert(writes == 2U);
    }

    present[SUCCESSOR][0] = false;
    bool exists;
    assert(!companion_joint_ota_nvs_probe_successor(expected, &exists));
    assert(seed_mode(expected, true) == COMPANION_JOINT_OTA_SUCCESSOR_REFUSED);
    present[SUCCESSOR][0] = true;
    durable[SUCCESSOR][0][0] ^= 1U;
    assert(!companion_joint_ota_nvs_probe_successor(expected, &exists));
    assert(seed_mode(expected, true) == COMPANION_JOINT_OTA_SUCCESSOR_REFUSED);
    assert(writes == 2U);
}

static void check_trial(const companion_joint_ota_record_t *expected, int boots) {
    const unsigned before_writes = writes, before_rw = rw_opens, before_auth = auth_calls;
    companion_joint_ota_journal_snapshot_t snapshot;
    uint8_t untouched[sizeof(snapshot)];
    memset(untouched, 0xA5, sizeof(untouched));
    memcpy(&snapshot, untouched, sizeof(snapshot));
    assert(companion_joint_ota_nvs_read_successor_trial(expected, &snapshot) == (boots >= 0));
    if (boots < 0) {
        assert(memcmp(&snapshot, untouched, sizeof(snapshot)) == 0);
    } else {
        const unsigned generation = 2U + (unsigned)boots;
        assert(snapshot.present && snapshot.generation == generation &&
               snapshot.slot == (generation & 1U));
        assert(snapshot.record.stage == COMPANION_JOINT_OTA_S3_TRIAL &&
               snapshot.record.sequence == generation && snapshot.record.s3_boots == boots &&
               snapshot.record.u5_boots == 0U &&
               snapshot.record.transaction_id == expected->transaction_id &&
               memcmp(snapshot.record.manifest_sha256, expected->manifest_sha256, 32U) == 0);
    }
    assert(writes == before_writes && rw_opens == before_rw && auth_calls == before_auth);
}

static void put_successor(size_t slot, const companion_joint_ota_record_t *record,
                          uint32_t generation) {
    assert(companion_joint_ota_journal_encode(record, generation, durable[SUCCESSOR][slot],
                                              SLOT_BYTES));
    present[SUCCESSOR][slot] = true;
}

static void test_trial_recovery(const companion_joint_ota_record_t *expected) {
    for (cut_t failure = NO_CUT; failure <= LOSE_READBACK; ++failure) {
        memset(present[SUCCESSOR], 0, sizeof(present[SUCCESSOR]));
        check_trial(expected, -1);
        companion_joint_ota_nvs_t journal = {0};
        companion_joint_ota_t owner = {0};
        assert(companion_joint_ota_nvs_seed_successor(&journal, &owner, expected, false, allowed,
                                                      NULL) ==
               COMPANION_JOINT_OTA_SUCCESSOR_CREATED);
        check_trial(expected, -1);
        companion_joint_ota_event_t event = {.transaction_id = expected->transaction_id,
                                             .sequence = 1U,
                                             .kind = COMPANION_JOINT_OTA_INSTALL,
                                             .authorized = true,
                                             .u5_safe = true,
                                             .old_pair_verified = true,
                                             .s3_candidate_verified = true,
                                             .u5_candidate_verified = true};
        assert(companion_joint_ota_step(&owner, &event));
        check_trial(expected, -1);
        event.kind = COMPANION_JOINT_OTA_POWER_READY;
        event.sequence++;
        event.stable_power = true;
        cut = failure;
        assert(companion_joint_ota_step(&owner, &event) == (failure == NO_CUT));
        if (failure == NO_CUT) {
            check_trial(expected, 0);
            fail_read_in = 5U; // Two journal loads, then the opposite-slot readback.
            check_trial(expected, -1);
            assert(fail_read_in == 0U);
            event.kind = COMPANION_JOINT_OTA_S3_BOOT;
            for (unsigned boots = 1U; boots <= COMPANION_JOINT_OTA_MAX_BOOTS; ++boots) {
                event.sequence++;
                assert(companion_joint_ota_step(&owner, &event));
                check_trial(expected, (int)boots);
            }
            event.sequence++;
            assert(companion_joint_ota_step(&owner, &event));
            assert(owner.record.stage == COMPANION_JOINT_OTA_ROLLBACK);
        }
        companion_joint_ota_nvs_close(&journal);
        cut = NO_CUT;
        if (failure == NO_CUT) {
            companion_joint_ota_journal_snapshot_t snapshot;
            assert(companion_joint_ota_nvs_read_successor_trial(expected, &snapshot));
            assert(snapshot.record.stage == COMPANION_JOINT_OTA_ROLLBACK &&
                   snapshot.record.s3_boots == COMPANION_JOINT_OTA_MAX_BOOTS);
        } else {
            check_trial(expected, failure == CUT_AFTER_COMMIT || failure == LOSE_READBACK ? 0 : -1);
        }
        bool exists;
        assert(companion_joint_ota_nvs_probe_successor(expected, &exists) ==
               (failure == CUT_BEFORE_COMMIT));
        if (failure != CUT_BEFORE_COMMIT) {
            assert(seed_mode(expected, true) == COMPANION_JOINT_OTA_SUCCESSOR_REFUSED);
        }
    }

    companion_joint_ota_record_t current = *expected;
    current.stage = COMPANION_JOINT_OTA_S3_TRIAL;
    current.sequence = 2U;
    companion_joint_ota_record_t prior = *expected;
    prior.stage = COMPANION_JOINT_OTA_WAIT_POWER;
    prior.sequence = 1U;
    for (uint8_t boots = 0U; boots <= COMPANION_JOINT_OTA_MAX_BOOTS; ++boots) {
        const uint8_t slot = (uint8_t)(current.sequence & 1U);
        put_successor(slot, &current, current.sequence);
        put_successor(1U - slot, &prior, prior.sequence);
        check_trial(expected, boots);

        const companion_joint_ota_record_t wrong_tx =
            candidate(expected->transaction_id + 1U, 0x13);
        const companion_joint_ota_record_t wrong_digest = candidate(expected->transaction_id, 0x14);
        check_trial(&wrong_tx, -1);
        check_trial(&wrong_digest, -1);
        present[SUCCESSOR][1U - slot] = false;
        check_trial(expected, -1);
        present[SUCCESSOR][1U - slot] = true;
        durable[SUCCESSOR][1U - slot][0] ^= 1U;
        check_trial(expected, -1);
        put_successor(1U - slot, &prior, prior.sequence - 1U);
        check_trial(expected, -1);
        companion_joint_ota_record_t invalid = prior;
        invalid.manifest_sha256[0] ^= 1U;
        put_successor(1U - slot, &invalid, prior.sequence);
        check_trial(expected, -1);
        invalid = prior;
        invalid.transaction_id++;
        put_successor(1U - slot, &invalid, prior.sequence);
        check_trial(expected, -1);
        invalid = prior;
        invalid.s3_boots++;
        put_successor(1U - slot, &invalid, prior.sequence);
        check_trial(expected, -1);
        put_successor(1U - slot, &prior, prior.sequence);
        invalid = current;
        invalid.u5_boots = 1U;
        put_successor(slot, &invalid, current.sequence);
        check_trial(expected, -1);
        invalid = current;
        invalid.sequence++;
        put_successor(slot, &invalid, current.sequence);
        check_trial(expected, -1);
        invalid = current;
        invalid.stage = COMPANION_JOINT_OTA_U5_TRANSFER;
        put_successor(slot, &invalid, current.sequence);
        check_trial(expected, -1);
        present[SUCCESSOR][slot] = false;
        check_trial(expected, -1);
        put_successor(slot, &current, current.sequence);
        durable[SUCCESSOR][slot][0] ^= 1U;
        check_trial(expected, -1);
        put_successor(1U - slot, &current, current.sequence);
        put_successor(slot, &prior, prior.sequence);
        check_trial(expected, -1);

        prior = current;
        current.sequence++;
        current.s3_boots++;
    }
}

static void test_trial_coordinator_commit(const companion_joint_ota_record_t *expected) {
    companion_joint_ota_record_t trial = *expected;
    trial.stage = COMPANION_JOINT_OTA_S3_TRIAL;
    trial.sequence = 2U;
    companion_joint_ota_record_t prior = *expected;
    prior.stage = COMPANION_JOINT_OTA_WAIT_POWER;
    prior.sequence = 1U;
    for (cut_t failure = NO_CUT; failure <= LOSE_READBACK; ++failure) {
        put_successor(0U, &trial, 2U);
        put_successor(1U, &prior, 1U);
        companion_joint_ota_nvs_t journal = {0};
        companion_joint_ota_t owner = {0};
        const unsigned before_writes = writes, before_rw = rw_opens;
        assert(!companion_joint_ota_nvs_restore_successor_trial(&journal, &owner, expected, 1U,
                                                                allowed, NULL));
        auth_calls = 0U;
        deny_from = 2U;
        assert(!companion_joint_ota_nvs_restore_successor_trial(&journal, &owner, expected, 2U,
                                                                allowed, NULL));
        deny_from = 0U;
        assert(!owner.initialized && !journal.initialized);
        assert(companion_joint_ota_nvs_restore_successor_trial(&journal, &owner, expected, 2U,
                                                               allowed, NULL));
        assert(writes == before_writes && rw_opens == before_rw && !owner.health_active);
        const companion_joint_ota_event_t measured = {.transaction_id = expected->transaction_id,
                                                      .sequence = 3U,
                                                      .kind = COMPANION_JOINT_OTA_S3_BOOT};
        cut = failure;
        assert(companion_joint_ota_step(&owner, &measured) == (failure == NO_CUT));
        companion_joint_ota_nvs_close(&journal);
        owner = (companion_joint_ota_t){0};
        cut = NO_CUT;
        const uint32_t durable_generation = failure == CUT_BEFORE_COMMIT ? 2U : 3U;
        assert(companion_joint_ota_nvs_restore_successor_trial(&journal, &owner, expected,
                                                               durable_generation, allowed, NULL));
        if (durable_generation == 2U) {
            assert(companion_joint_ota_step(&owner, &measured));
        } else {
            assert(!companion_joint_ota_step(&owner, &measured));
        }
        assert(owner.record.s3_boots == 1U);
        assert(writes == before_writes + (failure == CUT_BEFORE_COMMIT ? 2U : 1U));
        companion_joint_ota_nvs_close(&journal);
    }
}

static uint8_t read_measured_boot(void) {
    companion_s3_cota_candidate_boot_nvs_t nvs = {0};
    companion_s3_cota_candidate_boot_snapshot_t snapshot;
    assert(companion_s3_cota_candidate_boot_nvs_open(&nvs));
    assert(companion_s3_cota_candidate_boot_journal_load(&nvs.journal.backend, &snapshot));
    companion_s3_cota_candidate_boot_nvs_close(&nvs);
    if (!snapshot.present) {
        return 0U;
    }
    assert(snapshot.record.identity.transaction_id == cota_successor_boot.hint.seed.transaction_id);
    assert(memcmp(snapshot.record.identity.package_sha256, cota_successor_boot.hint.package_sha256,
                  32U) == 0);
    assert(memcmp(snapshot.record.identity.image_sha256,
                  cota_successor_boot.manifest.images[1].sha256, 32U) == 0);
    return snapshot.record.attempts;
}

static void test_paired_boot_commits(const companion_joint_ota_record_t *expected) {
    companion_joint_ota_record_t trial = *expected;
    trial.stage = COMPANION_JOINT_OTA_S3_TRIAL;
    trial.sequence = 2U;
    companion_joint_ota_record_t prior = *expected;
    prior.stage = COMPANION_JOINT_OTA_WAIT_POWER;
    prior.sequence = 1U;
    cota_successor_boot.hint.seed = *expected;
    memset(cota_successor_boot.hint.package_sha256, 0x35, 32U);
    memset(cota_successor_boot.manifest.images[1].sha256, 0x57, 32U);
    for (size_t ns = SUCCESSOR; ns <= MEASURED_BOOT; ++ns) {
        for (cut_t failure = NO_CUT; failure <= LOSE_READBACK; ++failure) {
            cota_successor_boot.pending_boot_goal = 0U;
            memset(present[MEASURED_BOOT], 0, sizeof(present[MEASURED_BOOT]));
            put_successor(0U, &trial, 2U);
            put_successor(1U, &prior, 1U);
            assert(
                companion_joint_ota_nvs_read_successor_trial(expected, &cota_successor_boot.trial));
            cut_ns = ns;
            cut = failure;
            assert(cota_successor_boot_record(0U) == (failure == NO_CUT));
            assert(!cota_successor_boot.record_window);
            cut = NO_CUT;
            if (failure != NO_CUT) {
                assert(!cota_successor_joint.initialized && !cota_successor_joint_nvs.initialized);
                assert(companion_joint_ota_nvs_read_successor_trial(expected,
                                                                    &cota_successor_boot.trial));
                const uint8_t measured = read_measured_boot();
                assert(measured == (ns == MEASURED_BOOT && failure == CUT_BEFORE_COMMIT ? 0U : 1U));
                assert(cota_successor_boot.trial.record.s3_boots ==
                       (ns == SUCCESSOR && failure != CUT_BEFORE_COMMIT ? 1U : 0U));
                assert(cota_successor_boot_record(measured));
            }
            assert(read_measured_boot() == 1U && cota_successor_joint.record.s3_boots == 1U);
            assert(cota_successor_joint.record.sequence == 3U);
            companion_joint_ota_nvs_close(&cota_successor_joint_nvs);
            cota_successor_joint = (companion_joint_ota_t){0};
        }
    }
    cota_successor_boot.pending_boot_goal = 0U;
    memset(present[MEASURED_BOOT], 0, sizeof(present[MEASURED_BOOT]));
    put_successor(0U, &trial, 2U);
    put_successor(1U, &prior, 1U);
    assert(companion_joint_ota_nvs_read_successor_trial(expected, &cota_successor_boot.trial));
    auth_calls = 0U;
    deny_from = 5U; // Revoke after setting the measured blob and before acknowledging its commit.
    assert(!cota_successor_boot_record(0U) && auth_calls == 5U);
    assert(read_measured_boot() == 0U);
    check_trial(expected, 0);
    deny_from = 0U;
    assert(cota_successor_boot_record(0U));
    assert(read_measured_boot() == 1U && cota_successor_joint.record.s3_boots == 1U);
    companion_joint_ota_nvs_close(&cota_successor_joint_nvs);
    cota_successor_joint = (companion_joint_ota_t){0};
}

static void test_cold_fallback(const companion_joint_ota_record_t *expected) {
    companion_joint_ota_record_t trial = *expected;
    trial.stage = COMPANION_JOINT_OTA_S3_TRIAL;
    trial.sequence = 2U;
    companion_joint_ota_record_t prior = *expected;
    prior.stage = COMPANION_JOINT_OTA_WAIT_POWER;
    prior.sequence = 1U;
    cut_ns = SUCCESSOR;
    for (uint8_t measured = 1U;; --measured) {
        assert(read_measured_boot() == measured);
        for (cut_t failure = NO_CUT; failure <= LOSE_READBACK; ++failure) {
            put_successor(0U, &trial, 2U);
            put_successor(1U, &prior, 1U);
            assert(
                companion_joint_ota_nvs_read_successor_trial(expected, &cota_successor_boot.trial));
            const unsigned before = writes;
            cut_skip = measured; /* Cut the FAIL commit, not the catch-up S3_BOOT. */
            cut = failure;
            assert(cota_successor_boot_begin_rollback(measured) == (failure == NO_CUT));
            assert(!cota_successor_boot.record_window && !cota_successor_joint_nvs.initialized);
            cut = NO_CUT;
            assert(
                companion_joint_ota_nvs_read_successor_trial(expected, &cota_successor_boot.trial));
            if (failure == CUT_BEFORE_COMMIT) {
                assert(cota_successor_boot.trial.record.stage == COMPANION_JOINT_OTA_S3_TRIAL);
                assert(cota_successor_boot.trial.record.s3_boots == measured);
                assert(cota_successor_boot_begin_rollback(measured));
                assert(companion_joint_ota_nvs_read_successor_trial(expected,
                                                                    &cota_successor_boot.trial));
            }
            const companion_joint_ota_journal_snapshot_t *rollback = &cota_successor_boot.trial;
            assert(rollback->record.stage == COMPANION_JOINT_OTA_ROLLBACK &&
                   rollback->record.s3_boots == measured && rollback->generation == 3U + measured);
            assert(!cota_successor_boot_begin_rollback(measured));
            assert(writes == before + 1U + measured + (failure == CUT_BEFORE_COMMIT ? 1U : 0U));
            assert(read_measured_boot() == measured);
        }
        if (measured == 0U) {
            break;
        }
        memset(present[MEASURED_BOOT], 0, sizeof(present[MEASURED_BOOT]));
    }
}

static void test_paired_health_recovery(const companion_joint_ota_record_t *expected) {
    companion_joint_ota_record_t prior = *expected;
    prior.stage = COMPANION_JOINT_OTA_S3_TRIAL;
    prior.sequence = 2U;
    companion_joint_ota_record_t trial = prior;
    trial.sequence++;
    trial.s3_boots = 1U;
    put_successor(0U, &prior, prior.sequence);
    put_successor(1U, &trial, trial.sequence);

    companion_joint_ota_nvs_t journal = {0};
    companion_joint_ota_t owner = {0};
    assert(companion_joint_ota_nvs_restore_successor_trial(&journal, &owner, expected, 3U, allowed,
                                                          NULL));
    companion_joint_ota_event_t event = {.transaction_id = expected->transaction_id,
                                         .sequence = 4U,
                                         .kind = COMPANION_JOINT_OTA_SUCCESSOR_PAIR_READY,
                                         .s3_candidate_verified = true,
                                         .u5_candidate_verified = true,
                                         .new_pair_verified = true,
                                         .s3_healthy = true,
                                         .u5_healthy = true,
                                         .stable_power = true,
                                         .u5_safe = true};
    assert(!companion_joint_ota_step(&owner, &event)); /* No current link. */
    event.link_healthy = true;
    cut_ns = SUCCESSOR;
    cut = LOSE_READBACK;
    assert(!companion_joint_ota_step(&owner, &event));
    cut = NO_CUT;
    companion_joint_ota_nvs_close(&journal);

    assert(companion_joint_ota_nvs_read_successor_trial(expected, &cota_successor_boot.trial));
    const companion_joint_ota_record_t *record = &cota_successor_boot.trial.record;
    assert(record->stage == COMPANION_JOINT_OTA_HEALTH && record->sequence == 4U &&
           record->s3_boots == 1U && record->u5_boots == 1U);
    assert(!cota_successor_boot_record(1U));

    owner = (companion_joint_ota_t){0};
    assert(companion_joint_ota_nvs_restore_successor_trial(&journal, &owner, expected, 4U, allowed,
                                                          NULL));
    event.kind = COMPANION_JOINT_OTA_HEALTH_SAMPLE;
    const uint32_t gap = COMPANION_JOINT_OTA_MAX_HEALTH_GAP_MS;
    const uint32_t start = gap + 2U;
    const uint32_t confirm_at = start + COMPANION_JOINT_OTA_HEALTH_MS;
    event.sequence++;
    event.now_ms = 1U;
    assert(companion_joint_ota_step(&owner, &event));
    for (event.now_ms = start; event.now_ms <= confirm_at; event.now_ms += gap) {
        event.sequence++;
        cut = event.now_ms == confirm_at ? LOSE_READBACK : NO_CUT;
        assert(companion_joint_ota_step(&owner, &event) == (cut == NO_CUT));
        if (cut == NO_CUT) {
            assert(owner.record.stage == COMPANION_JOINT_OTA_HEALTH);
        }
    }
    cut = NO_CUT;
    companion_joint_ota_nvs_close(&journal);
    assert(companion_joint_ota_nvs_read_successor_trial(expected, &cota_successor_boot.trial));
    assert(record->stage == COMPANION_JOINT_OTA_CONFIRM && record->sequence == event.sequence &&
           record->s3_boots == 1U && record->u5_boots == 1U);
    owner = (companion_joint_ota_t){0};
    assert(!companion_joint_ota_nvs_restore_successor_trial(&journal, &owner, expected, 5U, allowed,
                                                           NULL));
    const unsigned before_rebind = writes;
    assert(companion_joint_ota_nvs_rebind_successor_confirm(&journal, &owner, expected, 5U, allowed,
                                                            NULL));
    assert(owner.record.stage == COMPANION_JOINT_OTA_CONFIRM_RECOVERY &&
           owner.record.sequence == event.sequence && !owner.health_active);
    assert(writes == before_rebind);
    companion_joint_ota_nvs_close(&journal);
    companion_joint_ota_record_t paired = trial;
    paired.stage = COMPANION_JOINT_OTA_HEALTH;
    paired.sequence = 4U;
    paired.u5_boots = 1U;
    put_successor(0U, &paired, paired.sequence);
    put_successor(1U, &trial, trial.sequence);
    assert(companion_joint_ota_nvs_read_successor_trial(expected, &cota_successor_boot.trial));
    assert(cota_successor_boot_begin_rollback(1U));
    assert(companion_joint_ota_nvs_read_successor_trial(expected, &cota_successor_boot.trial));
    assert(record->stage == COMPANION_JOINT_OTA_ROLLBACK && record->sequence == 5U &&
           record->s3_boots == 1U && record->u5_boots == 1U);
}

int main(void) {
    companion_joint_ota_record_t old = candidate(18U, 0x12U);
    old.stage = COMPANION_JOINT_OTA_COMPLETED;
    old.sequence = 725U;
    present[PREDECESSOR][0] = true;
    assert(companion_joint_ota_journal_encode(&old, 42U, durable[PREDECESSOR][0], SLOT_BYTES));
    uint8_t preserved[SLOT_BYTES];
    memcpy(preserved, durable[PREDECESSOR][0], sizeof(preserved));
    const companion_joint_ota_record_t expected = candidate(19U, 0x13U);
    bool exists = true;
    assert(companion_joint_ota_nvs_probe_successor(&expected, &exists) && !exists);
    assert(seed_mode(&expected, true) == COMPANION_JOINT_OTA_SUCCESSOR_REFUSED);
    assert(writes == 0U);

    for (cut_t failure = NO_CUT; failure <= LOSE_READBACK; ++failure) {
        memset(present[SUCCESSOR], 0, sizeof(present[SUCCESSOR]));
        cut = failure;
        writes = 0U;
        assert(seed(&expected) == (failure == NO_CUT ? COMPANION_JOINT_OTA_SUCCESSOR_CREATED
                                                     : COMPANION_JOINT_OTA_SUCCESSOR_REFUSED));
        cut = NO_CUT;
        assert(seed(&expected) == (failure == CUT_BEFORE_COMMIT
                                       ? COMPANION_JOINT_OTA_SUCCESSOR_CREATED
                                       : COMPANION_JOINT_OTA_SUCCESSOR_RESTORED));
        assert(writes == (failure == CUT_BEFORE_COMMIT ? 2U : 1U));
    }

    writes = 0U;
    assert(companion_joint_ota_nvs_probe_successor(&expected, &exists) && exists);
    assert(seed_mode(&expected, true) == COMPANION_JOINT_OTA_SUCCESSOR_RESTORED);
    deny_from = 1U;
    assert(seed(&expected) == COMPANION_JOINT_OTA_SUCCESSOR_REFUSED);
    deny_from = 0U;
    const companion_joint_ota_record_t wrong_manifest = candidate(19U, 0x14U);
    const companion_joint_ota_record_t wrong_tx = candidate(20U, 0x13U);
    assert(!companion_joint_ota_nvs_probe_successor(&wrong_manifest, &exists));
    assert(!companion_joint_ota_nvs_probe_successor(&wrong_tx, &exists));
    assert(seed(&wrong_manifest) == COMPANION_JOINT_OTA_SUCCESSOR_REFUSED);
    assert(seed(&wrong_tx) == COMPANION_JOINT_OTA_SUCCESSOR_REFUSED);

    companion_joint_ota_record_t advanced = expected;
    advanced.stage = COMPANION_JOINT_OTA_S3_TRIAL;
    advanced.sequence = 2U;
    assert(companion_joint_ota_journal_encode(&advanced, 1U, durable[SUCCESSOR][1], SLOT_BYTES));
    present[SUCCESSOR][1] = true;
    assert(!companion_joint_ota_nvs_probe_successor(&expected, &exists));
    assert(seed(&expected) == COMPANION_JOINT_OTA_SUCCESSOR_REFUSED);
    durable[SUCCESSOR][1][0] ^= 1U;
    assert(!companion_joint_ota_nvs_probe_successor(&expected, &exists));
    assert(seed(&expected) == COMPANION_JOINT_OTA_SUCCESSOR_REFUSED);
    memset(durable[SUCCESSOR][1], 0xff, SLOT_BYTES);
    assert(!companion_joint_ota_nvs_probe_successor(&expected, &exists));
    assert(seed(&expected) == COMPANION_JOINT_OTA_SUCCESSOR_REFUSED);
    assert(writes == 0U);

    memset(present[SUCCESSOR], 0, sizeof(present[SUCCESSOR]));
    auth_calls = 0U;
    deny_from = 4U;
    assert(seed(&expected) == COMPANION_JOINT_OTA_SUCCESSOR_REFUSED);
    assert(!present[SUCCESSOR][0] && writes == 1U);
    deny_from = 0U;
    assert(seed(&expected) == COMPANION_JOINT_OTA_SUCCESSOR_CREATED);
    test_wait_power(&expected);
    test_trial_recovery(&expected);
    test_trial_coordinator_commit(&expected);
    test_paired_boot_commits(&expected);
    test_cold_fallback(&expected);
    test_paired_health_recovery(&expected);
    assert(predecessor_opens == 0U);
    assert(memcmp(preserved, durable[PREDECESSOR][0], sizeof(preserved)) == 0);
    assert(!present[PREDECESSOR][1]);
    puts("PASS: successor through CONFIRM, commit cuts and cold fallback, Tx18 intact");
}
