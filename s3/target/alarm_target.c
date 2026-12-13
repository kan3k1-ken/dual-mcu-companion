#include "alarm_target.h"

#include "cJSON.h"
#include "esp_attr.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "mbedtls/sha256.h"

#include <errno.h>
#include <string.h>
#include <sys/stat.h>

#define ALARM_PATH "/config/alarms.json"
#define ALARM_JSON_BYTES 8192U

static EXT_RAM_BSS_ATTR companion_s3_alarm_service_t alarm_service;
static EXT_RAM_BSS_ATTR char alarm_json[ALARM_JSON_BYTES];
static companion_s3_storage_target_adapter_t *alarm_storage;
static companion_s3_sd_storage_backend_t *alarm_backend;
static atomic_bool *storage_busy;
static StaticSemaphore_t alarm_mutex_control;
static SemaphoreHandle_t alarm_mutex;
static uint64_t load_retry_at_ms;

static bool json_uint(const cJSON *object, const char *key, uint32_t maximum, uint32_t *value) {
    const cJSON *number = cJSON_GetObjectItemCaseSensitive(object, key);
    if (!cJSON_IsNumber(number) || !(number->valuedouble >= 0.0) ||
        !(number->valuedouble <= (double)maximum)) {
        return false;
    }
    *value = (uint32_t)number->valuedouble;
    return (double)*value == number->valuedouble;
}

static cJSON *encode_state(const companion_s3_alarm_state_t *state) {
    cJSON *root = cJSON_CreateObject();
    cJSON *items = root == NULL ? NULL : cJSON_AddArrayToObject(root, "items");
    if (items == NULL || cJSON_AddNumberToObject(root, "schemaVersion", 1) == NULL) {
        cJSON_Delete(root);
        return NULL;
    }
    for (size_t i = 0U; i < COMPANION_S3_ALARM_MAX_ITEMS; ++i) {
        const companion_s3_alarm_item_t *item = &state->items[i];
        if (item->id == 0U) {
            continue;
        }
        cJSON *entry = cJSON_CreateObject();
        if (entry == NULL || cJSON_AddNumberToObject(entry, "id", item->id) == NULL ||
            cJSON_AddNumberToObject(entry, "minuteOfDay", item->minute_of_day) == NULL ||
            cJSON_AddNumberToObject(entry, "claimedDay", item->claimed_day) == NULL ||
            cJSON_AddBoolToObject(entry, "enabled", item->enabled) == NULL ||
            cJSON_AddStringToObject(entry, "label", item->label) == NULL ||
            !cJSON_AddItemToArray(items, entry)) {
            cJSON_Delete(entry);
            cJSON_Delete(root);
            return NULL;
        }
    }
    return root;
}

static bool save_alarms(void *context, const companion_s3_alarm_state_t *state) {
    (void)context;
    bool expected = false;
    if (!atomic_compare_exchange_strong(storage_busy, &expected, true)) {
        return false;
    }
    bool saved = false;
    bool pending = false;
    cJSON *root = encode_state(state);
    companion_s3_storage_write_manifest_t manifest = {0};
    if (root != NULL && cJSON_PrintPreallocated(root, alarm_json, sizeof(alarm_json), false)) {
        const size_t length = strlen(alarm_json);
        manifest.byte_count = (uint32_t)length;
        if (mbedtls_sha256((const uint8_t *)alarm_json, length, manifest.sha256, 0) == 0 &&
            companion_s3_storage_target_adapter_begin(alarm_storage, ALARM_PATH, sizeof(ALARM_PATH),
                                                      &manifest)
                .accepted) {
            saved = companion_s3_storage_target_adapter_write(alarm_storage,
                                                              (const uint8_t *)alarm_json, length)
                        .accepted &&
                    companion_s3_storage_target_adapter_commit(alarm_storage).accepted;
            pending = !saved;
        }
    }
    if (pending) {
        (void)companion_s3_storage_target_adapter_abort(alarm_storage);
    }
    cJSON_Delete(root);
    atomic_store(storage_busy, false);
    return saved;
}

static bool decode_state(const cJSON *root) {
    uint32_t version = 0U;
    const cJSON *items = cJSON_GetObjectItemCaseSensitive(root, "items");
    if (!cJSON_IsObject(root) || cJSON_GetArraySize(root) != 2 ||
        !json_uint(root, "schemaVersion", 1U, &version) || version != 1U || !cJSON_IsArray(items) ||
        cJSON_GetArraySize(items) > (int)COMPANION_S3_ALARM_MAX_ITEMS) {
        return false;
    }
    alarm_service.staged = (companion_s3_alarm_state_t){0};
    size_t slot = 0U;
    const cJSON *entry;
    cJSON_ArrayForEach(entry, items) {
        companion_s3_alarm_item_t *item = &alarm_service.staged.items[slot++];
        uint32_t minute = 0U;
        const cJSON *label = cJSON_GetObjectItemCaseSensitive(entry, "label");
        const cJSON *enabled = cJSON_GetObjectItemCaseSensitive(entry, "enabled");
        if (!cJSON_IsObject(entry) || cJSON_GetArraySize(entry) != 5 ||
            !json_uint(entry, "id", UINT32_MAX, &item->id) || item->id == 0U ||
            !json_uint(entry, "minuteOfDay", 1439U, &minute) ||
            !json_uint(entry, "claimedDay", 50000U, &item->claimed_day) || !cJSON_IsBool(enabled) ||
            !cJSON_IsString(label) || strlen(label->valuestring) >= sizeof(item->label)) {
            return false;
        }
        item->minute_of_day = (uint16_t)minute;
        item->enabled = cJSON_IsTrue(enabled);
        memcpy(item->label, label->valuestring, strlen(label->valuestring) + 1U);
    }
    return companion_s3_alarm_restore(&alarm_service, &alarm_service.staged);
}

static void load_alarms(void) {
    const uint64_t now_ms = (uint64_t)esp_timer_get_time() / 1000U;
    bool expected = false;
    if (alarm_service.loaded || now_ms < load_retry_at_ms || !alarm_backend->mounted ||
        !companion_s3_storage_is_mounted(alarm_storage->storage) ||
        companion_s3_storage_is_degraded(alarm_storage->storage) ||
        !atomic_compare_exchange_strong(storage_busy, &expected, true)) {
        return;
    }
    load_retry_at_ms = now_ms + 5000U;
    size_t length = 0U;
    /* Read through the journal recovery path before deciding the file is absent. */
    if (companion_s3_sd_storage_backend_read_committed(alarm_backend, ALARM_PATH,
                                                       sizeof(ALARM_PATH), (uint8_t *)alarm_json,
                                                       sizeof(alarm_json) - 1U, &length)) {
        if (companion_s3_alarm_json_text_valid(alarm_json, length)) {
            alarm_json[length] = '\0';
            cJSON *root = cJSON_ParseWithLengthOpts(alarm_json, length + 1U, NULL, true);
            (void)decode_state(root);
            cJSON_Delete(root);
        }
    } else {
        struct stat info;
        if (stat(COMPANION_S3_SD_BASE_PATH ALARM_PATH, &info) != 0 && errno == ENOENT &&
            stat(COMPANION_S3_SD_BASE_PATH "/.bak" ALARM_PATH, &info) != 0 && errno == ENOENT) {
            alarm_service.staged = (companion_s3_alarm_state_t){0};
            (void)companion_s3_alarm_restore(&alarm_service, &alarm_service.staged);
        }
    }
    atomic_store(storage_busy, false);
}

bool companion_s3_alarm_target_init(companion_s3_storage_target_adapter_t *storage,
                                    companion_s3_sd_storage_backend_t *backend,
                                    atomic_bool *resource_busy) {
    if (storage == NULL || backend == NULL || resource_busy == NULL || alarm_mutex != NULL) {
        return false;
    }
    alarm_storage = storage;
    alarm_backend = backend;
    storage_busy = resource_busy;
    companion_s3_alarm_init(&alarm_service, save_alarms, NULL);
    alarm_mutex = xSemaphoreCreateMutexStatic(&alarm_mutex_control);
    return alarm_mutex != NULL;
}

companion_s3_alarm_service_t *companion_s3_alarm_target_lock(void) {
    if (alarm_mutex == NULL || xSemaphoreTake(alarm_mutex, 0U) != pdTRUE) {
        return NULL;
    }
    load_alarms();
    return &alarm_service;
}

void companion_s3_alarm_target_unlock(void) { (void)xSemaphoreGive(alarm_mutex); }
