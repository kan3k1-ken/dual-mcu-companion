#include "joint_ota_nvs.h"

#include <string.h>

static const char *const slot_keys[2] = {"journal0", "journal1"};

static bool read_slot(void *context, uint8_t slot, uint8_t *bytes, size_t length) {
    const companion_joint_ota_nvs_t *target = context;
    if (target == NULL || !target->initialized || slot > 1U || bytes == NULL ||
        length != COMPANION_JOINT_OTA_JOURNAL_BYTES) {
        return false;
    }
    uint8_t result[COMPANION_JOINT_OTA_JOURNAL_BYTES];
    size_t actual = sizeof(result);
    esp_err_t error = target->has_handle
                          ? nvs_get_blob(target->handle, slot_keys[slot], result, &actual)
                          : ESP_ERR_NVS_NOT_FOUND;
    if (error == ESP_ERR_NVS_NOT_FOUND) {
        memset(result, UINT8_MAX, sizeof(result));
    } else if (error != ESP_OK || actual != sizeof(result)) {
        return false;
    } else {
        uint8_t non_erased = 0U;
        for (size_t i = 0U; i < sizeof(result); ++i) {
            non_erased |= (uint8_t)~result[i];
        }
        if (non_erased == 0U) {
            return false; // An NVS value is present, not an erased slot.
        }
    }
    memcpy(bytes, result, sizeof(result));
    return true;
}

static bool write_slot(void *context, uint8_t slot, const uint8_t *bytes, size_t length) {
    companion_joint_ota_nvs_t *target = context;
    if (target == NULL || !target->initialized || target->pending || slot > 1U || bytes == NULL ||
        length != COMPANION_JOINT_OTA_JOURNAL_BYTES || !target->write_allowed(target->context)) {
        return false;
    }
    if (!target->writable) {
        nvs_handle_t handle;
        if (nvs_open(target->namespace_name, NVS_READWRITE, &handle) != ESP_OK) {
            return false;
        }
        if (target->has_handle) {
            nvs_close(target->handle);
        }
        target->handle = handle;
        target->has_handle = true;
        target->writable = true;
    }
    // NVS writes a new blob version before retiring the old one. The other
    // journal key survives this update, including NVS page garbage collection.
    if (!target->write_allowed(target->context) ||
        nvs_set_blob(target->handle, slot_keys[slot], bytes, length) != ESP_OK) {
        return false;
    }
    target->pending = true;
    target->pending_slot = slot;
    return true;
}

static bool sync_slot(void *context, uint8_t slot) {
    companion_joint_ota_nvs_t *target = context;
    if (target == NULL || !target->initialized || !target->pending ||
        slot != target->pending_slot || !target->write_allowed(target->context) ||
        nvs_commit(target->handle) != ESP_OK) {
        return false;
    }
    target->pending = false;
    return true;
}

void companion_joint_ota_nvs_close(companion_joint_ota_nvs_t *target) {
    if (target == NULL) {
        return;
    }
    if (target->has_handle) {
        nvs_close(target->handle);
    }
    *target = (companion_joint_ota_nvs_t){0};
}

static bool open_namespace(companion_joint_ota_nvs_t *target, const char *namespace_name,
                           companion_joint_ota_write_allowed_fn write_allowed, void *context,
                           companion_joint_ota_journal_snapshot_t *snapshot) {
    if (target == NULL || target->initialized || write_allowed == NULL || snapshot == NULL) {
        return false;
    }
    nvs_handle_t handle = 0;
    const esp_err_t error = nvs_open(namespace_name, NVS_READONLY, &handle);
    if (error != ESP_OK && error != ESP_ERR_NVS_NOT_FOUND) {
        return false;
    }
    *target = (companion_joint_ota_nvs_t){.write_allowed = write_allowed,
                                          .context = context,
                                          .namespace_name = namespace_name,
                                          .handle = handle,
                                          .initialized = true,
                                          .has_handle = error == ESP_OK};
    const companion_joint_ota_journal_backend_t backend = {
        .context = target, .read = read_slot, .write = write_slot, .sync = sync_slot};
    companion_joint_ota_journal_snapshot_t loaded;
    if (!companion_joint_ota_journal_init(&target->journal, &backend) ||
        !companion_joint_ota_journal_load(&backend, &loaded)) {
        companion_joint_ota_nvs_close(target);
        return false;
    }
    *snapshot = loaded;
    return true;
}

bool companion_joint_ota_nvs_open(companion_joint_ota_nvs_t *target,
                                  companion_joint_ota_write_allowed_fn write_allowed, void *context,
                                  companion_joint_ota_journal_snapshot_t *snapshot) {
    return open_namespace(target, "joint_ota", write_allowed, context, snapshot);
}

static bool valid_seed(const companion_joint_ota_record_t *expected) {
    uint8_t test_record[COMPANION_JOINT_OTA_JOURNAL_BYTES];
    return expected != NULL && expected->stage == COMPANION_JOINT_OTA_VERIFIED &&
           expected->sequence == 0U && expected->s3_boots == 0U && expected->u5_boots == 0U &&
           companion_joint_ota_journal_encode(expected, 0U, test_record, sizeof(test_record));
}

static bool exact_seed(companion_joint_ota_nvs_t *target,
                       const companion_joint_ota_journal_snapshot_t *loaded,
                       const companion_joint_ota_record_t *expected) {
    uint8_t other[COMPANION_JOINT_OTA_JOURNAL_BYTES];
    uint8_t missing[COMPANION_JOINT_OTA_JOURNAL_BYTES];
    memset(missing, UINT8_MAX, sizeof(missing));
    const companion_joint_ota_record_t *r = &loaded->record;
    /* The older-slot fallback must not hide evidence of later state. */
    return loaded->present && loaded->generation == 0U && loaded->slot == 0U &&
           r->transaction_id == expected->transaction_id &&
           memcmp(r->manifest_sha256, expected->manifest_sha256, sizeof(r->manifest_sha256)) == 0 &&
           r->stage == COMPANION_JOINT_OTA_VERIFIED && r->sequence == 0U && r->s3_boots == 0U &&
           r->u5_boots == 0U && read_slot(target, 1U, other, sizeof(other)) &&
           memcmp(other, missing, sizeof(other)) == 0;
}

static bool exact_wait_power(companion_joint_ota_nvs_t *target,
                             const companion_joint_ota_journal_snapshot_t *loaded,
                             const companion_joint_ota_record_t *expected) {
    uint8_t seed[COMPANION_JOINT_OTA_JOURNAL_BYTES];
    uint8_t first[COMPANION_JOINT_OTA_JOURNAL_BYTES];
    const companion_joint_ota_record_t *r = &loaded->record;
    /* WAIT_POWER can only be the first event after the exact seed.
     * Neither an orphan record nor fallback from a damaged slot can resume. */
    return loaded->present && loaded->generation == 1U && loaded->slot == 1U &&
           r->stage == COMPANION_JOINT_OTA_WAIT_POWER && r->sequence == 1U && r->s3_boots == 0U &&
           r->u5_boots == 0U && r->transaction_id == expected->transaction_id &&
           memcmp(r->manifest_sha256, expected->manifest_sha256, sizeof(r->manifest_sha256)) == 0 &&
           companion_joint_ota_journal_encode(expected, 0U, seed, sizeof(seed)) &&
           read_slot(target, 0U, first, sizeof(first)) && memcmp(first, seed, sizeof(seed)) == 0;
}

static bool never_write(void *context) {
    (void)context;
    return false;
}

bool companion_joint_ota_nvs_probe_successor(const companion_joint_ota_record_t *expected,
                                             bool *exists) {
    companion_joint_ota_journal_snapshot_t loaded;
    companion_joint_ota_nvs_t target = {0};
    if (exists == NULL || !valid_seed(expected) ||
        !open_namespace(&target, "cota_successor", never_write, NULL, &loaded)) {
        return false;
    }
    const bool ok = !loaded.present || exact_seed(&target, &loaded, expected) ||
                    exact_wait_power(&target, &loaded, expected);
    *exists = loaded.present;
    companion_joint_ota_nvs_close(&target);
    return ok;
}

static bool exact_trial(companion_joint_ota_nvs_t *target,
                        const companion_joint_ota_journal_snapshot_t *loaded,
                        const companion_joint_ota_record_t *expected, bool read_only) {
    const companion_joint_ota_record_t *r = &loaded->record;
    const bool rollback = read_only && r->stage == COMPANION_JOINT_OTA_ROLLBACK;
    const bool confirm = read_only && r->stage == COMPANION_JOINT_OTA_CONFIRM;
    const bool paired =
        r->stage == COMPANION_JOINT_OTA_HEALTH || confirm || (rollback && r->u5_boots == 1U);
    const uint32_t generation =
        2U + r->s3_boots + (paired ? 1U : 0U) + (rollback || confirm ? 1U : 0U);
    const uint32_t min_confirm_samples =
        1U + COMPANION_JOINT_OTA_HEALTH_MS / COMPANION_JOINT_OTA_MAX_HEALTH_GAP_MS;
    bool ok = false;
    if (loaded->present && (rollback || paired || r->stage == COMPANION_JOINT_OTA_S3_TRIAL) &&
        r->u5_boots == (paired ? 1U : 0U) && (!paired || r->s3_boots != 0U) &&
        r->transaction_id == expected->transaction_id &&
        memcmp(r->manifest_sha256, expected->manifest_sha256, sizeof(r->manifest_sha256)) == 0 &&
        loaded->generation == generation &&
        (confirm ? r->sequence >= generation - 1U + min_confirm_samples
                 : r->sequence == generation) &&
        loaded->slot == (generation & 1U)) {
        companion_joint_ota_record_t previous = *r;
        previous.sequence--;
        if (confirm) {
            /* The HEALTH sampling sequences were volatile; verify the exact
             * durable predecessor, not the last in-memory sample number. */
            previous.stage = COMPANION_JOINT_OTA_HEALTH;
            previous.sequence = generation - 1U;
        } else if (rollback) {
            previous.stage = paired ? COMPANION_JOINT_OTA_HEALTH : COMPANION_JOINT_OTA_S3_TRIAL;
        } else if (paired) {
            previous.stage = COMPANION_JOINT_OTA_S3_TRIAL;
            previous.u5_boots = 0U;
        } else if (r->s3_boots == 0U) {
            previous.stage = COMPANION_JOINT_OTA_WAIT_POWER;
        } else {
            previous.s3_boots--;
        }
        uint8_t wanted[COMPANION_JOINT_OTA_JOURNAL_BYTES];
        uint8_t other[COMPANION_JOINT_OTA_JOURNAL_BYTES];
        ok = companion_joint_ota_journal_encode(&previous, generation - 1U, wanted,
                                                sizeof(wanted)) &&
             read_slot(target, (uint8_t)(1U - loaded->slot), other, sizeof(other)) &&
             memcmp(wanted, other, sizeof(wanted)) == 0;
    }
    return ok;
}

bool companion_joint_ota_nvs_read_successor_trial(
    const companion_joint_ota_record_t *expected,
    companion_joint_ota_journal_snapshot_t *snapshot) {
    companion_joint_ota_nvs_t target = {0};
    companion_joint_ota_journal_snapshot_t loaded;
    if (snapshot == NULL || !valid_seed(expected) ||
        !open_namespace(&target, "cota_successor", never_write, NULL, &loaded)) {
        return false;
    }
    const bool ok = exact_trial(&target, &loaded, expected, true);
    companion_joint_ota_nvs_close(&target);
    if (ok) {
        *snapshot = loaded;
    }
    return ok;
}

bool companion_joint_ota_nvs_restore_successor_trial(companion_joint_ota_nvs_t *target,
                                                     companion_joint_ota_t *owner,
                                                     const companion_joint_ota_record_t *expected,
                                                     uint32_t measured_generation,
                                                     companion_joint_ota_write_allowed_fn permitted,
                                                     void *context) {
    companion_joint_ota_journal_snapshot_t loaded;
    if (owner == NULL || owner->initialized || !valid_seed(expected) || permitted == NULL ||
        !permitted(context) ||
        !open_namespace(target, "cota_successor", permitted, context, &loaded)) {
        return false;
    }
    if (loaded.generation == measured_generation && exact_trial(target, &loaded, expected, false) &&
        permitted(context) &&
        companion_joint_ota_restore(owner, &loaded.record, companion_joint_ota_journal_save,
                                    &target->journal)) {
        return true;
    }
    companion_joint_ota_nvs_close(target);
    return false;
}

bool companion_joint_ota_nvs_rebind_successor_confirm(
    companion_joint_ota_nvs_t *target, companion_joint_ota_t *owner,
    const companion_joint_ota_record_t *expected, uint32_t measured_generation,
    companion_joint_ota_write_allowed_fn permitted, void *context) {
    companion_joint_ota_journal_snapshot_t loaded;
    if (owner == NULL || owner->initialized || !valid_seed(expected) || permitted == NULL ||
        !permitted(context) ||
        !open_namespace(target, "cota_successor", permitted, context, &loaded)) {
        return false;
    }
    if (loaded.record.stage == COMPANION_JOINT_OTA_CONFIRM &&
        loaded.generation == measured_generation && exact_trial(target, &loaded, expected, true) &&
        permitted(context)) {
        /* Keep durable CONFIRM until native and peer reconciliation is
         * complete. Every rebind starts without a trusted health window. */
        loaded.record.stage = COMPANION_JOINT_OTA_CONFIRM_RECOVERY;
        if (companion_joint_ota_restore(owner, &loaded.record, companion_joint_ota_journal_save,
                                        &target->journal)) {
            return true;
        }
    }
    companion_joint_ota_nvs_close(target);
    return false;
}

companion_joint_ota_successor_seed_t companion_joint_ota_nvs_seed_successor(
    companion_joint_ota_nvs_t *target, companion_joint_ota_t *owner,
    const companion_joint_ota_record_t *expected, bool must_exist,
    companion_joint_ota_write_allowed_fn permitted, void *context) {
    companion_joint_ota_journal_snapshot_t loaded;
    if (owner == NULL || owner->initialized || !valid_seed(expected) || permitted == NULL ||
        !permitted(context) ||
        !open_namespace(target, "cota_successor", permitted, context, &loaded)) {
        return COMPANION_JOINT_OTA_SUCCESSOR_REFUSED;
    }
    if (loaded.present) {
        if ((exact_seed(target, &loaded, expected) ||
             (must_exist && exact_wait_power(target, &loaded, expected))) &&
            permitted(context) &&
            companion_joint_ota_restore(owner, &loaded.record, companion_joint_ota_journal_save,
                                        &target->journal)) {
            return COMPANION_JOINT_OTA_SUCCESSOR_RESTORED;
        }
    } else if (!must_exist &&
               companion_joint_ota_begin(owner, expected, companion_joint_ota_journal_save,
                                         &target->journal) &&
               permitted(context)) {
        return COMPANION_JOINT_OTA_SUCCESSOR_CREATED;
    }
    *owner = (companion_joint_ota_t){0};
    companion_joint_ota_nvs_close(target);
    return COMPANION_JOINT_OTA_SUCCESSOR_REFUSED;
}
