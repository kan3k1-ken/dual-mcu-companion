#include "member_directory_target.h"

#include "esp_log.h"
#include "esp_random.h"
#include "mbedtls/pkcs5.h"
#include "nvs.h"
#include "sdkconfig.h"

#include <string.h>

#define MEMBER_NVS_NAMESPACE "members_v1"
#define MEMBER_NVS_LEGACY_TABLE_KEY "table"
#define MEMBER_NVS_HEADER_KEY "hdr"
#define MEMBER_NVS_HEADER_BYTES 16U
#define MEMBER_NVS_SLOT_FIXED_BYTES 68U
#define MEMBER_NVS_SLOT_MAX_BYTES (MEMBER_NVS_SLOT_FIXED_BYTES + COMPANION_S3_MEMBER_NAME_BYTES)

#if defined(CONFIG_NVS_ENCRYPTION) && CONFIG_NVS_ENCRYPTION
static const char *const kMemberNvsTag = "member_nvs";
static const char *const kMemberSlotKeys[COMPANION_S3_MEMBER_MAX_COUNT] = {
    "s0", "s1", "s2", "s3", "s4", "s5", "s6",
};

static void wipe(void *buffer, size_t length) {
    volatile uint8_t *bytes = buffer;
    while (length != 0U) {
        *bytes++ = 0U;
        --length;
    }
}

static void put_u16_le(uint8_t *dst, uint16_t value) {
    dst[0] = (uint8_t)(value & 0xFFU);
    dst[1] = (uint8_t)((value >> 8U) & 0xFFU);
}

static uint16_t get_u16_le(const uint8_t *src) {
    return (uint16_t)((uint16_t)src[0] | ((uint16_t)src[1] << 8U));
}

static void put_u32_le(uint8_t *dst, uint32_t value) {
    dst[0] = (uint8_t)(value & 0xFFU);
    dst[1] = (uint8_t)((value >> 8U) & 0xFFU);
    dst[2] = (uint8_t)((value >> 16U) & 0xFFU);
    dst[3] = (uint8_t)((value >> 24U) & 0xFFU);
}

static uint32_t get_u32_le(const uint8_t *src) {
    return (uint32_t)src[0] | ((uint32_t)src[1] << 8U) | ((uint32_t)src[2] << 16U) |
           ((uint32_t)src[3] << 24U);
}

static void put_i64_le(uint8_t *dst, int64_t value) {
    const uint64_t raw = (uint64_t)value;
    for (unsigned i = 0U; i < 8U; ++i) {
        dst[i] = (uint8_t)((raw >> (8U * i)) & 0xFFU);
    }
}

static int64_t get_i64_le(const uint8_t *src) {
    uint64_t raw = 0ULL;
    for (unsigned i = 0U; i < 8U; ++i) {
        raw |= ((uint64_t)src[i]) << (8U * i);
    }
    return (int64_t)raw;
}

static size_t pack_slot(const companion_s3_member_slot_t *slot,
                        uint8_t out[MEMBER_NVS_SLOT_MAX_BYTES]) {
    if (slot == NULL || slot->id == 0U || slot->name_length == 0U ||
        slot->name_length > COMPANION_S3_MEMBER_NAME_BYTES) {
        return 0U;
    }
    put_u32_le(out + 0U, slot->id);
    put_u32_le(out + 4U, slot->credential_epoch);
    put_i64_le(out + 8U, slot->expires_at_unix_ms);
    put_u16_le(out + 16U, slot->permissions);
    out[18] = slot->forever;
    out[19] = slot->name_length;
    memcpy(out + 20U, slot->salt, COMPANION_S3_MEMBER_SALT_BYTES);
    memcpy(out + 36U, slot->verifier, COMPANION_S3_MEMBER_VERIFIER_BYTES);
    memcpy(out + MEMBER_NVS_SLOT_FIXED_BYTES, slot->name, slot->name_length);
    return MEMBER_NVS_SLOT_FIXED_BYTES + (size_t)slot->name_length;
}

static bool unpack_slot(const uint8_t *data, size_t length, companion_s3_member_slot_t *slot) {
    if (data == NULL || slot == NULL || length <= MEMBER_NVS_SLOT_FIXED_BYTES ||
        length > MEMBER_NVS_SLOT_MAX_BYTES) {
        return false;
    }
    const uint8_t name_length = data[19];
    if (name_length == 0U || name_length > COMPANION_S3_MEMBER_NAME_BYTES ||
        length != MEMBER_NVS_SLOT_FIXED_BYTES + (size_t)name_length) {
        return false;
    }
    memset(slot, 0, sizeof(*slot));
    slot->id = get_u32_le(data + 0U);
    slot->credential_epoch = get_u32_le(data + 4U);
    slot->expires_at_unix_ms = get_i64_le(data + 8U);
    slot->permissions = get_u16_le(data + 16U);
    slot->forever = data[18];
    slot->name_length = name_length;
    memcpy(slot->salt, data + 20U, COMPANION_S3_MEMBER_SALT_BYTES);
    memcpy(slot->verifier, data + 36U, COMPANION_S3_MEMBER_VERIFIER_BYTES);
    memcpy(slot->name, data + MEMBER_NVS_SLOT_FIXED_BYTES, name_length);
    return slot->id != 0U;
}

static bool tables_equal(const companion_s3_member_table_t *lhs,
                         const companion_s3_member_table_t *rhs) {
    if (lhs->version != rhs->version || lhs->next_id != rhs->next_id ||
        lhs->global_epoch != rhs->global_epoch) {
        return false;
    }
    for (size_t i = 0U; i < COMPANION_S3_MEMBER_MAX_COUNT; ++i) {
        const companion_s3_member_slot_t *a = &lhs->slots[i];
        const companion_s3_member_slot_t *b = &rhs->slots[i];
        if (a->id != b->id) {
            return false;
        }
        if (a->id == 0U) {
            continue;
        }
        if (a->credential_epoch != b->credential_epoch ||
            a->expires_at_unix_ms != b->expires_at_unix_ms || a->permissions != b->permissions ||
            a->forever != b->forever || a->name_length != b->name_length ||
            memcmp(a->name, b->name, a->name_length) != 0 ||
            memcmp(a->salt, b->salt, sizeof(a->salt)) != 0 ||
            memcmp(a->verifier, b->verifier, sizeof(a->verifier)) != 0) {
            return false;
        }
    }
    return true;
}
#endif

static companion_s3_member_load_result_t load_table(void *context,
                                                    companion_s3_member_table_t *table) {
    (void)context;
#if !defined(CONFIG_NVS_ENCRYPTION) || !CONFIG_NVS_ENCRYPTION
    (void)table;
    return COMPANION_S3_MEMBER_LOAD_ERROR;
#else
    nvs_handle_t handle;
    const esp_err_t opened = nvs_open(MEMBER_NVS_NAMESPACE, NVS_READONLY, &handle);
    if (opened == ESP_ERR_NVS_NOT_FOUND) {
        return COMPANION_S3_MEMBER_LOAD_EMPTY;
    }
    if (opened != ESP_OK) {
        return COMPANION_S3_MEMBER_LOAD_ERROR;
    }
    uint8_t header[MEMBER_NVS_HEADER_BYTES] = {0};
    size_t header_len = sizeof(header);
    const esp_err_t hdr_err = nvs_get_blob(handle, MEMBER_NVS_HEADER_KEY, header, &header_len);
    if (hdr_err == ESP_OK) {
        if (header_len != MEMBER_NVS_HEADER_BYTES) {
            nvs_close(handle);
            return COMPANION_S3_MEMBER_LOAD_ERROR;
        }
        memset(table, 0, sizeof(*table));
        table->version = get_u32_le(header + 0U);
        table->next_id = get_u32_le(header + 4U);
        table->global_epoch = get_u32_le(header + 8U);
        const uint32_t active_mask = get_u32_le(header + 12U);
        const uint32_t allowed_mask = (1U << COMPANION_S3_MEMBER_MAX_COUNT) - 1U;
        if ((active_mask & ~allowed_mask) != 0U) {
            nvs_close(handle);
            return COMPANION_S3_MEMBER_LOAD_ERROR;
        }
        uint8_t slot_buf[MEMBER_NVS_SLOT_MAX_BYTES] = {0};
        for (size_t i = 0U; i < COMPANION_S3_MEMBER_MAX_COUNT; ++i) {
            if ((active_mask & (1U << i)) == 0U) {
                continue;
            }
            size_t slot_len = sizeof(slot_buf);
            const esp_err_t slot_err =
                nvs_get_blob(handle, kMemberSlotKeys[i], slot_buf, &slot_len);
            const bool unpacked =
                slot_err == ESP_OK && unpack_slot(slot_buf, slot_len, &table->slots[i]);
            wipe(slot_buf, sizeof(slot_buf));
            if (!unpacked) {
                wipe(table, sizeof(*table));
                nvs_close(handle);
                return COMPANION_S3_MEMBER_LOAD_ERROR;
            }
        }
        nvs_close(handle);
        return COMPANION_S3_MEMBER_LOAD_OK;
    }
    if (hdr_err != ESP_ERR_NVS_NOT_FOUND) {
        nvs_close(handle);
        return COMPANION_S3_MEMBER_LOAD_ERROR;
    }

    size_t legacy_len = sizeof(*table);
    const esp_err_t loaded = nvs_get_blob(handle, MEMBER_NVS_LEGACY_TABLE_KEY, table, &legacy_len);
    nvs_close(handle);
    if (loaded == ESP_ERR_NVS_NOT_FOUND) {
        return COMPANION_S3_MEMBER_LOAD_EMPTY;
    }
    return loaded == ESP_OK && legacy_len == sizeof(*table) ? COMPANION_S3_MEMBER_LOAD_OK
                                                            : COMPANION_S3_MEMBER_LOAD_ERROR;
#endif
}

static bool save_table(void *context, const companion_s3_member_table_t *table) {
#if !defined(CONFIG_NVS_ENCRYPTION) || !CONFIG_NVS_ENCRYPTION
    (void)context;
    (void)table;
    return false;
#else
    companion_s3_member_directory_target_t *target = context;
    nvs_handle_t handle;
    esp_err_t err = nvs_open(MEMBER_NVS_NAMESPACE, NVS_READWRITE, &handle);
    if (target == NULL || err != ESP_OK) {
        ESP_LOGW(kMemberNvsTag, "save_table open failed err=0x%x", (unsigned)err);
        return false;
    }

    size_t legacy_len = 0U;
    if (nvs_get_blob(handle, MEMBER_NVS_LEGACY_TABLE_KEY, NULL, &legacy_len) == ESP_OK) {
        const esp_err_t erase_legacy = nvs_erase_key(handle, MEMBER_NVS_LEGACY_TABLE_KEY);
        if (erase_legacy == ESP_OK || erase_legacy == ESP_ERR_NVS_NOT_FOUND) {
            (void)nvs_commit(handle);
        }
    }

    uint32_t active_mask = 0U;
    uint8_t packed[MEMBER_NVS_SLOT_MAX_BYTES] = {0};
    uint8_t existing[MEMBER_NVS_SLOT_MAX_BYTES] = {0};
    bool ok = true;
    for (size_t i = 0U; ok && i < COMPANION_S3_MEMBER_MAX_COUNT; ++i) {
        const companion_s3_member_slot_t *slot = &table->slots[i];
        if (slot->id == 0U) {
            err = nvs_erase_key(handle, kMemberSlotKeys[i]);
            if (err != ESP_OK && err != ESP_ERR_NVS_NOT_FOUND) {
                ESP_LOGW(kMemberNvsTag, "save_table erase slot=%u failed err=0x%x", (unsigned)i,
                         (unsigned)err);
                ok = false;
            }
            continue;
        }
        active_mask |= (1U << i);
        const size_t packed_len = pack_slot(slot, packed);
        if (packed_len == 0U) {
            ok = false;
            break;
        }
        size_t existing_len = sizeof(existing);
        const bool same =
            nvs_get_blob(handle, kMemberSlotKeys[i], existing, &existing_len) == ESP_OK &&
            existing_len == packed_len && memcmp(existing, packed, packed_len) == 0;
        wipe(existing, sizeof(existing));
        if (!same) {
            err = nvs_set_blob(handle, kMemberSlotKeys[i], packed, packed_len);
            if (err != ESP_OK) {
                ESP_LOGW(kMemberNvsTag, "save_table set slot=%u len=%u failed err=0x%x",
                         (unsigned)i, (unsigned)packed_len, (unsigned)err);
                ok = false;
            }
        }
        wipe(packed, sizeof(packed));
    }
    wipe(packed, sizeof(packed));
    wipe(existing, sizeof(existing));

    if (ok) {
        uint8_t header[MEMBER_NVS_HEADER_BYTES] = {0};
        put_u32_le(header + 0U, table->version);
        put_u32_le(header + 4U, table->next_id);
        put_u32_le(header + 8U, table->global_epoch);
        put_u32_le(header + 12U, active_mask);
        err = nvs_set_blob(handle, MEMBER_NVS_HEADER_KEY, header, sizeof(header));
        if (err != ESP_OK) {
            ESP_LOGW(kMemberNvsTag, "save_table set hdr failed err=0x%x", (unsigned)err);
            ok = false;
        }
    }
    if (ok) {
        err = nvs_commit(handle);
        if (err != ESP_OK) {
            ESP_LOGW(kMemberNvsTag, "save_table commit failed err=0x%x", (unsigned)err);
            ok = false;
        }
    }
    nvs_close(handle);

    wipe(&target->verify_workspace, sizeof(target->verify_workspace));
    const bool matched =
        ok && load_table(context, &target->verify_workspace) == COMPANION_S3_MEMBER_LOAD_OK &&
        tables_equal(table, &target->verify_workspace);
    wipe(&target->verify_workspace, sizeof(target->verify_workspace));
    return matched;
#endif
}

static bool random_bytes(void *context, uint8_t *bytes, size_t length) {
    (void)context;
    esp_fill_random(bytes, length);
    return true;
}

static bool derive_pin(void *context, const char *pin, const uint8_t *salt, uint8_t *verifier) {
    (void)context;
    return mbedtls_pkcs5_pbkdf2_hmac_ext(
               MBEDTLS_MD_SHA256, (const unsigned char *)pin, COMPANION_S3_MEMBER_PIN_DIGITS, salt,
               COMPANION_S3_MEMBER_SALT_BYTES, COMPANION_S3_OWNER_PIN_ITERATIONS,
               COMPANION_S3_MEMBER_VERIFIER_BYTES, verifier) == 0;
}

static bool pin_taken_by_owner(void *context, const char *pin, bool *taken) {
    companion_s3_member_directory_target_t *target = context;
    if (target == NULL || target->owner == NULL) {
        return false;
    }
    return companion_s3_owner_identity_target_matches_pin(target->owner, pin,
                                                          COMPANION_S3_MEMBER_PIN_DIGITS, taken);
}

static bool next_session(void *context, uint32_t *session_id) {
    companion_s3_member_directory_target_t *target = context;
    return target->next_session_id(target->session_context, session_id);
}

static bool lock_target(companion_s3_member_directory_target_t *target, TickType_t wait) {
    return target != NULL && target->mutex != NULL && xSemaphoreTake(target->mutex, wait) == pdTRUE;
}

bool companion_s3_member_directory_target_init(
    companion_s3_member_directory_target_t *target, companion_s3_owner_identity_target_t *owner,
    bool (*next_session_id)(void *context, uint32_t *session_id), void *session_context) {
    if (target == NULL || owner == NULL || next_session_id == NULL) {
        return false;
    }
    *target = (companion_s3_member_directory_target_t){
        .owner = owner,
        .session_context = session_context,
        .next_session_id = next_session_id,
    };
    target->mutex = xSemaphoreCreateMutexStatic(&target->mutex_storage);
    const companion_s3_member_config_t config = {
        .context = target,
        .load = load_table,
        .save = save_table,
        .random_bytes = random_bytes,
        .derive_pin = derive_pin,
        .pin_taken_by_owner = pin_taken_by_owner,
        .next_session_id = next_session,
    };
    return target->mutex != NULL && companion_s3_member_directory_init(&target->directory, &config);
}

bool companion_s3_member_directory_target_list(companion_s3_member_directory_target_t *target,
                                               companion_s3_member_view_t *views, size_t capacity,
                                               size_t *count, const char **reason) {
    if (count != NULL) {
        *count = 0U;
    }
    if (reason != NULL) {
        *reason = "RESOURCE_BUSY";
    }
    if (views == NULL || count == NULL || reason == NULL ||
        !lock_target(target, pdMS_TO_TICKS(1000U))) {
        return false;
    }
    if (!target->directory.initialized) {
        *reason = "CREDENTIAL_UNAVAILABLE";
        (void)xSemaphoreGive(target->mutex);
        return false;
    }
    if (target->directory.storage_fault) {
        *reason = "PERSISTENCE_FAILED";
        (void)xSemaphoreGive(target->mutex);
        return false;
    }
    *count = companion_s3_member_directory_list(&target->directory, views, capacity);
    *reason = "OK";
    (void)xSemaphoreGive(target->mutex);
    return true;
}

const char *companion_s3_member_directory_target_create(
    companion_s3_member_directory_target_t *target, const uint8_t *name, size_t name_length,
    bool forever, int64_t expires_at_unix_ms, uint16_t permissions,
    companion_s3_member_view_t *created, char generated_pin[COMPANION_S3_MEMBER_PIN_DIGITS + 1U]) {
    if (!lock_target(target, pdMS_TO_TICKS(1000U))) {
        return "RESOURCE_BUSY";
    }
    const char *reason = companion_s3_member_directory_create(&target->directory, name, name_length,
                                                              forever, expires_at_unix_ms,
                                                              permissions, created, generated_pin);
    (void)xSemaphoreGive(target->mutex);
    return reason;
}

const char *companion_s3_member_directory_target_update(
    companion_s3_member_directory_target_t *target, uint32_t member_id, const uint8_t *name,
    size_t name_length, bool forever, int64_t expires_at_unix_ms, uint16_t permissions,
    companion_s3_member_view_t *updated) {
    if (!lock_target(target, pdMS_TO_TICKS(1000U))) {
        return "RESOURCE_BUSY";
    }
    const char *reason =
        companion_s3_member_directory_update(&target->directory, member_id, name, name_length,
                                             forever, expires_at_unix_ms, permissions, updated);
    (void)xSemaphoreGive(target->mutex);
    return reason;
}

const char *companion_s3_member_directory_target_reset_pin(
    companion_s3_member_directory_target_t *target, uint32_t member_id,
    char generated_pin[COMPANION_S3_MEMBER_PIN_DIGITS + 1U], uint32_t *new_epoch) {
    if (!lock_target(target, pdMS_TO_TICKS(1000U))) {
        return "RESOURCE_BUSY";
    }
    const char *reason = companion_s3_member_directory_reset_pin(&target->directory, member_id,
                                                                 generated_pin, new_epoch);
    (void)xSemaphoreGive(target->mutex);
    return reason;
}

const char *
companion_s3_member_directory_target_delete(companion_s3_member_directory_target_t *target,
                                            uint32_t member_id) {
    if (!lock_target(target, pdMS_TO_TICKS(1000U))) {
        return "RESOURCE_BUSY";
    }
    const char *reason = companion_s3_member_directory_delete(&target->directory, member_id);
    (void)xSemaphoreGive(target->mutex);
    return reason;
}

const char *companion_s3_member_directory_target_login(
    companion_s3_member_directory_target_t *target, const char *pin, size_t pin_length,
    bool wall_clock_ready, int64_t now_unix_ms, uint32_t now_ms,
    companion_s3_session_grant_t *grant, companion_s3_member_view_t *matched) {
    if (!lock_target(target, pdMS_TO_TICKS(1000U))) {
        return "RESOURCE_BUSY";
    }
    const char *reason = companion_s3_member_directory_authenticate(
        &target->directory, pin, pin_length, wall_clock_ready, now_unix_ms, now_ms, grant, matched);
    (void)xSemaphoreGive(target->mutex);
    return reason;
}
