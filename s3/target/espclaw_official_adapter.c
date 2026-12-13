#include "espclaw_official_adapter.h"

#include <dirent.h>
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "app_claw.h"
#include "app_capabilities.h"
#include "cJSON.h"
#include "claw_cap.h"
#include "claw_paths.h"
#include "claw_task.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_vfs_fat.h"
#include "espclaw_fat_recovery.h"
#include "espclaw_official_call_queue.h"
#include "espclaw_official_filesystem.h"
#include "espclaw_provider_config.h"
#include "espclaw_provider_policy.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "ramfs.h"
#include "wear_levelling.h"

static const char *const TAG = "s3_claw_adapter";
static bool s_system_mounted;
static bool s_storage_mounted;
static bool s_ramfs_mounted;
static bool s_runtime_started;
static bool s_companion_group_registered;
static companion_s3_espclaw_status_provider_fn s_status_provider;
static void *s_status_provider_context;

static wl_handle_t s_storage_wl_handle = WL_INVALID_HANDLE;
static companion_s3_espclaw_provider_policy_t s_provider_policy;

#define COMPANION_S3_ESPCLAW_WORKER_STACK_BYTES 12288U
#define COMPANION_S3_ESPCLAW_RECOVERY_MAX_DEPTH 8U

static esp_err_t status_get_execute(const char *input_json, const claw_cap_call_context_t *ctx,
                                    char *output, size_t output_size) {
    cJSON *input;
    bool empty_object;

    if (input_json == NULL || ctx == NULL || ctx->caller != CLAW_CAP_CALLER_ROOT_AGENT ||
        output == NULL || output_size == 0U) {
        return ESP_ERR_INVALID_ARG;
    }
    input = cJSON_Parse(input_json);
    empty_object = cJSON_IsObject(input) && input->child == NULL;
    cJSON_Delete(input);
    if (!empty_object) {
        (void)strlcpy(output, "status.get accepts no arguments", output_size);
        return ESP_ERR_INVALID_ARG;
    }
    if (!companion_s3_espclaw_official_read_status(output, output_size)) {
        (void)strlcpy(output, "S3 read-only status is currently unavailable", output_size);
        return ESP_ERR_INVALID_STATE;
    }
    return ESP_OK;
}

static const claw_cap_descriptor_t s_companion_descriptors[] = {
    {
        .id = "status.get",
        .name = "status_get",
        .family = "status",
        .description = "Read the current S3 and U5-link status without changing device state.",
        .kind = CLAW_CAP_KIND_CALLABLE,
        .cap_flags = CLAW_CAP_FLAG_CALLABLE_BY_LLM | CLAW_CAP_FLAG_ROOT_AGENT_ONLY,
        .input_schema_json =
            "{\"type\":\"object\",\"properties\":{},\"additionalProperties\":false}",
        .execute = status_get_execute,
    },
};

static const claw_cap_group_t s_companion_group = {
    .group_id = "companion_core",
    .plugin_name = "companion-core",
    .version = "1.0.0",
    .descriptors = s_companion_descriptors,
    .descriptor_count = sizeof(s_companion_descriptors) / sizeof(s_companion_descriptors[0]),
};

static esp_err_t register_companion_group(const app_claw_config_t *config,
                                          const app_claw_storage_paths_t *paths) {
    (void)config;
    (void)paths;
    return claw_cap_register_group(&s_companion_group);
}

static const app_capability_external_group_t s_companion_external_group = {
    .group_id = "companion_core",
    .display_name = "Companion Core",
    .llm_visible_by_default = true,
    .reg = register_companion_group,
};

static bool config_has_group(const char *configured, const char *group) {
    const size_t group_length = strlen(group);
    const char *cursor = configured;

    while (cursor != NULL && *cursor != '\0') {
        const char *start;
        const char *end;
        while (*cursor == ',' || *cursor == ' ' || *cursor == '\t') {
            ++cursor;
        }
        start = cursor;
        while (*cursor != '\0' && *cursor != ',') {
            ++cursor;
        }
        end = cursor;
        while (end > start && (end[-1] == ' ' || end[-1] == '\t')) {
            --end;
        }
        if ((size_t)(end - start) == group_length && strncmp(start, group, group_length) == 0) {
            return true;
        }
    }
    return false;
}

static bool config_require_group(char *configured, size_t configured_size, const char *group) {
    const size_t current_length = strlen(configured);
    const size_t group_length = strlen(group);
    const size_t separator_length = current_length == 0U ? 0U : 1U;

    if (config_has_group(configured, group)) {
        return true;
    }
    if (current_length + separator_length + group_length + 1U > configured_size) {
        return false;
    }
    if (current_length == 0U) {
        (void)memcpy(configured, group, group_length + 1U);
        return true;
    }
    configured[current_length] = ',';
    (void)memcpy(configured + current_length + 1U, group, group_length + 1U);
    return true;
}

bool companion_s3_espclaw_official_bind_status_provider(
    companion_s3_espclaw_status_provider_fn provider, void *context) {
    if (provider == NULL || s_runtime_started || s_status_provider != NULL) {
        return false;
    }
    s_status_provider = provider;
    s_status_provider_context = context;
    return true;
}

bool companion_s3_espclaw_official_read_status(char *output, size_t output_size) {
    return s_runtime_started && s_status_provider != NULL && output != NULL && output_size > 0U &&
           s_status_provider(s_status_provider_context, output, output_size);
}

typedef struct {
    companion_s3_espclaw_official_call_queue_t queue;
    char capability_output[COMPANION_S3_ESPCLAW_OFFICIAL_CALL_RESULT_MAX + 1U];
    char encoded_result[COMPANION_S3_ESPCLAW_OFFICIAL_CALL_RESULT_MAX + 1U];
} companion_s3_espclaw_worker_storage_t;

typedef struct {
    companion_s3_espclaw_worker_storage_t *storage;
    SemaphoreHandle_t mutex;
    TaskHandle_t worker_task;
} companion_s3_espclaw_worker_t;

static companion_s3_espclaw_worker_t s_xiaozhi_worker;

static void secure_clear(void *buffer, size_t bytes) {
    volatile uint8_t *target = buffer;

    if (target == NULL) {
        return;
    }
    for (size_t index = 0U; index < bytes; ++index) {
        target[index] = 0U;
    }
}

static bool worker_lock(companion_s3_espclaw_worker_t *worker) {
    return worker != NULL && worker->mutex != NULL &&
           xSemaphoreTake(worker->mutex, portMAX_DELAY) == pdTRUE;
}

static void worker_unlock(companion_s3_espclaw_worker_t *worker) {
    (void)xSemaphoreGive(worker->mutex);
}

static bool xiaozhi_bind_session(void *context, const char *session_id,
                                 const char *const *visible_groups, size_t visible_group_count) {
    companion_s3_espclaw_worker_t *worker = context;
    const char *selected_groups[1] = {NULL};
    size_t selected_group_count = 0U;
    bool bound;

    if (!s_runtime_started || worker == NULL || worker->storage == NULL || session_id == NULL ||
        session_id[0] == '\0') {
        return false;
    }
    if (!companion_s3_espclaw_provider_policy_select_groups(
            &s_provider_policy, visible_groups, visible_group_count, selected_groups,
            sizeof(selected_groups) / sizeof(selected_groups[0]), &selected_group_count) ||
        claw_cap_set_session_llm_visible_groups(session_id,
                                                selected_group_count > 0U ? selected_groups : NULL,
                                                selected_group_count) != ESP_OK ||
        !worker_lock(worker)) {
        return false;
    }
    bound =
        companion_s3_espclaw_official_call_queue_bind_session(&worker->storage->queue, session_id);
    worker_unlock(worker);
    if (!bound) {
        (void)claw_cap_set_session_llm_visible_groups(session_id, NULL, 0U);
    }
    return bound;
}

static void xiaozhi_clear_session(void *context, const char *session_id) {
    companion_s3_espclaw_worker_t *worker = context;

    if (s_runtime_started && session_id != NULL && session_id[0] != '\0') {
        if (worker != NULL && worker->storage != NULL && worker_lock(worker)) {
            (void)companion_s3_espclaw_official_call_queue_clear_session(&worker->storage->queue,
                                                                         session_id);
            worker_unlock(worker);
        }
        (void)claw_cap_set_session_llm_visible_groups(session_id, NULL, 0U);
    }
}

static claw_cap_call_context_t xiaozhi_call_context(const char *session_id, uint32_t request_id) {
    return (claw_cap_call_context_t){
        .request_id = request_id,
        .session_id = session_id,
        .channel = "xiaozhi",
        .chat_id = session_id,
        .caller = CLAW_CAP_CALLER_SUB_AGENT,
    };
}

static char *xiaozhi_build_tools_json(void *context, const char *session_id) {
    const claw_cap_call_context_t call_context = xiaozhi_call_context(session_id, 0U);
    char *all_visible_tools;
    char *restricted_tools;
    (void)context;

    if (!s_runtime_started || session_id == NULL || session_id[0] == '\0') {
        return NULL;
    }
    all_visible_tools = claw_cap_build_llm_tools_json(&call_context, false);
    if (all_visible_tools == NULL) {
        return NULL;
    }
    restricted_tools = companion_s3_espclaw_provider_policy_filter_tools_json(&s_provider_policy,
                                                                              all_visible_tools);
    free(all_visible_tools);
    return restricted_tools;
}

static void xiaozhi_free_json(void *context, char *json) {
    (void)context;
    free(json);
}

static bool encode_capability_result(const char *capability_output, bool is_error, char *output,
                                     size_t output_size) {
    cJSON *result = NULL;
    cJSON *content = NULL;
    cJSON *text = NULL;
    bool encoded = false;

    if (capability_output == NULL || output == NULL || output_size == 0U) {
        return false;
    }
    result = cJSON_CreateObject();
    content = cJSON_CreateArray();
    text = cJSON_CreateObject();
    if (result == NULL || content == NULL || text == NULL ||
        cJSON_AddStringToObject(text, "type", "text") == NULL ||
        cJSON_AddStringToObject(text, "text", capability_output) == NULL) {
        goto cleanup;
    }
    cJSON_AddItemToArray(content, text);
    text = NULL;
    cJSON_AddItemToObject(result, "content", content);
    content = NULL;
    if (cJSON_AddBoolToObject(result, "isError", is_error) == NULL) {
        goto cleanup;
    }
    encoded = cJSON_PrintPreallocated(result, output, (int)output_size, false);

cleanup:
    cJSON_Delete(text);
    cJSON_Delete(content);
    cJSON_Delete(result);
    return encoded;
}

static void xiaozhi_capability_worker(void *context) {
    companion_s3_espclaw_worker_t *worker = context;

    for (;;) {
        companion_s3_espclaw_official_call_t call = {0};
        claw_cap_call_context_t call_context;
        esp_err_t error;
        bool has_call = false;
        bool encoded;
        UBaseType_t stack_high_water;

        (void)ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        if (worker == NULL || worker->storage == NULL || !worker_lock(worker)) {
            continue;
        }
        if (worker->storage->queue.state == COMPANION_S3_ESPCLAW_OFFICIAL_CALL_QUEUED) {
            has_call = companion_s3_espclaw_official_call_queue_take_call(
                &worker->storage->queue, worker->storage->queue.call.session_id, &call);
        }
        worker_unlock(worker);
        if (!has_call) {
            continue;
        }

        call_context = xiaozhi_call_context(call.session_id, call.request_id);
        worker->storage->capability_output[0] = '\0';
        error = claw_cap_call(call.tool_name, call.arguments_json, &call_context,
                              worker->storage->capability_output,
                              sizeof(worker->storage->capability_output));
        encoded = encode_capability_result(worker->storage->capability_output, error != ESP_OK,
                                           worker->storage->encoded_result,
                                           sizeof(worker->storage->encoded_result));
        if (!encoded) {
            (void)strlcpy(worker->storage->encoded_result,
                          "{\"content\":[{\"type\":\"text\",\"text\":\"capability result encoding "
                          "failed\"}],\"isError\":true}",
                          sizeof(worker->storage->encoded_result));
        }
        if (worker_lock(worker)) {
            (void)companion_s3_espclaw_official_call_queue_complete(
                &worker->storage->queue, call.generation, call.session_id, call.request_id,
                worker->storage->encoded_result);
            worker_unlock(worker);
        }
        stack_high_water = uxTaskGetStackHighWaterMark(NULL);
        ESP_LOGI(TAG, "official capability completed request=%u stack_high_water=%u",
                 (unsigned)call.request_id, (unsigned)stack_high_water);
    }
}

static companion_s3_xiaozhi_mcp_dispatch_result_t
xiaozhi_call(void *context, const char *session_id, const char *tool_name,
             const char *arguments_json, uint32_t request_id, uint32_t now_ms, char *output,
             size_t output_size) {
    companion_s3_espclaw_worker_t *worker = context;
    bool submitted;

    if (!s_runtime_started || worker == NULL || worker->storage == NULL ||
        worker->worker_task == NULL || session_id == NULL || session_id[0] == '\0' ||
        tool_name == NULL || tool_name[0] == '\0' || arguments_json == NULL || request_id == 0U ||
        now_ms == 0U || output == NULL || output_size == 0U || !worker_lock(worker)) {
        return COMPANION_S3_XIAOZHI_MCP_DISPATCH_REJECTED;
    }
    submitted = companion_s3_espclaw_official_call_queue_submit(
        &worker->storage->queue, session_id, tool_name, arguments_json, request_id, now_ms);
    worker_unlock(worker);
    if (!submitted) {
        return COMPANION_S3_XIAOZHI_MCP_DISPATCH_REJECTED;
    }
    output[0] = '\0';
    xTaskNotifyGive(worker->worker_task);
    return COMPANION_S3_XIAOZHI_MCP_DISPATCH_DEFERRED;
}

static bool xiaozhi_take_result(void *context, const char *session_id, uint32_t *request_id,
                                char *output, size_t output_size) {
    companion_s3_espclaw_worker_t *worker = context;
    bool taken;

    if (worker == NULL || worker->storage == NULL || !worker_lock(worker)) {
        return false;
    }
    taken = companion_s3_espclaw_official_call_queue_take_result(
        &worker->storage->queue, session_id, request_id, output, output_size);
    worker_unlock(worker);
    return taken;
}

static bool xiaozhi_cancel(void *context, const char *session_id, uint32_t request_id) {
    companion_s3_espclaw_worker_t *worker = context;
    bool cancelled;

    if (worker == NULL || worker->storage == NULL || !worker_lock(worker)) {
        return false;
    }
    cancelled = companion_s3_espclaw_official_call_queue_cancel(&worker->storage->queue, session_id,
                                                                request_id);
    worker_unlock(worker);
    return cancelled;
}

static const companion_s3_xiaozhi_mcp_official_backend_t xiaozhi_backend = {
    .bind_session = xiaozhi_bind_session,
    .clear_session = xiaozhi_clear_session,
    .build_tools_json = xiaozhi_build_tools_json,
    .free_json = xiaozhi_free_json,
    .call = xiaozhi_call,
    .take_result = xiaozhi_take_result,
    .cancel = xiaozhi_cancel,
};

static bool start_xiaozhi_worker(void) {
    const claw_task_config_t worker_config = {
        .name = "claw_xz_cap",
        .stack_size = COMPANION_S3_ESPCLAW_WORKER_STACK_BYTES,
        .priority = 4U,
        .core_id = tskNO_AFFINITY,
        .stack_policy = CLAW_TASK_STACK_PREFER_PSRAM,
    };

    if (s_xiaozhi_worker.worker_task != NULL) {
        return true;
    }
    s_xiaozhi_worker.storage = heap_caps_calloc(1U, sizeof(*s_xiaozhi_worker.storage),
                                                MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (s_xiaozhi_worker.storage == NULL) {
        ESP_LOGE(TAG, "official capability queue requires PSRAM");
        return false;
    }
    companion_s3_espclaw_official_call_queue_init(&s_xiaozhi_worker.storage->queue);
    s_xiaozhi_worker.mutex = xSemaphoreCreateMutex();
    if (s_xiaozhi_worker.mutex == NULL ||
        claw_task_create(&worker_config, xiaozhi_capability_worker, &s_xiaozhi_worker,
                         &s_xiaozhi_worker.worker_task) != pdPASS) {
        if (s_xiaozhi_worker.mutex != NULL) {
            vSemaphoreDelete(s_xiaozhi_worker.mutex);
        }
        heap_caps_free(s_xiaozhi_worker.storage);
        s_xiaozhi_worker = (companion_s3_espclaw_worker_t){0};
        ESP_LOGE(TAG, "official capability worker failed to start");
        return false;
    }
    return true;
}

static void log_fatfs_info(const char *path) {
    uint64_t total = 0U;
    uint64_t free_bytes = 0U;

    if (esp_vfs_fat_info(path, &total, &free_bytes) != ESP_OK) {
        ESP_LOGW(TAG, "official Claw FATFS capacity unavailable: %s", path);
        return;
    }
    ESP_LOGI(TAG, "official Claw FATFS %s total=%" PRIu64 " used=%" PRIu64, path, total,
             total - free_bytes);
}

static bool mount_system_read_only(void *context, const char *path, const char *partition_label) {
    const esp_vfs_fat_mount_config_t config = {
        .max_files = 8,
        .allocation_unit_size = 4096,
        .disk_status_check_enable = false,
    };

    (void)context;
    if (s_system_mounted) {
        return true;
    }
    if (esp_vfs_fat_spiflash_mount_ro(path, partition_label, &config) != ESP_OK) {
        ESP_LOGW(TAG, "official Claw system mount unavailable; runtime remains disabled");
        return false;
    }
    s_system_mounted = true;
    log_fatfs_info(path);
    return true;
}

static void log_storage_fat_metadata(void) {
    uint8_t boot[64];
    uint8_t fat[32];

    if (wl_read(s_storage_wl_handle, 0U, boot, sizeof(boot)) != ESP_OK) {
        ESP_LOGW(TAG, "official Claw FAT boot metadata read failed");
        return;
    }
    const unsigned sector_bytes = (unsigned)boot[11] | ((unsigned)boot[12] << 8U);
    const unsigned reserved_sectors = (unsigned)boot[14] | ((unsigned)boot[15] << 8U);
    const unsigned fat_count = (unsigned)boot[16];
    uint32_t fat_sectors = (uint32_t)boot[22] | ((uint32_t)boot[23] << 8U);
    if (fat_sectors == 0U) {
        fat_sectors = (uint32_t)boot[36] | ((uint32_t)boot[37] << 8U) |
                      ((uint32_t)boot[38] << 16U) | ((uint32_t)boot[39] << 24U);
    }
    ESP_LOGI(TAG, "official Claw FAT metadata sector=%u cluster_sectors=%u reserved=%u fats=%u",
             sector_bytes, (unsigned)boot[13], reserved_sectors, fat_count);
    if (sector_bytes != 4096U || reserved_sectors == 0U || fat_sectors == 0U || fat_count == 0U ||
        fat_count > 2U) {
        ESP_LOGW(TAG, "official Claw FAT table metadata unavailable");
        return;
    }
    for (unsigned index = 0U; index < fat_count; ++index) {
        const uint64_t offset =
            (uint64_t)sector_bytes * (reserved_sectors + (uint64_t)index * fat_sectors);
        if (offset > UINT32_MAX ||
            wl_read(s_storage_wl_handle, (size_t)offset, fat, sizeof(fat)) != ESP_OK) {
            ESP_LOGW(TAG, "official Claw FAT copy=%u read failed", index + 1U);
            continue;
        }
        ESP_LOGI(TAG, "official Claw FAT copy=%u offset=%u sectors=%u", index + 1U,
                 (unsigned)offset, (unsigned)fat_sectors);
        ESP_LOG_BUFFER_HEX_LEVEL(TAG, fat, sizeof(fat), ESP_LOG_INFO);
    }
}

static bool mount_data_writable(void *context, const char *path, const char *partition_label) {
    const esp_vfs_fat_mount_config_t config = {
        .format_if_mount_failed = true,
        .max_files = 8,
        .allocation_unit_size = 4096,
        .disk_status_check_enable = false,
        .use_one_fat = false,
    };

    (void)context;
    if (s_storage_mounted) {
        return true;
    }
    if (!companion_s3_espclaw_fat_recover()) {
        ESP_LOGW(TAG, "official Claw FAT recovery unavailable");
        return false;
    }
    if (esp_vfs_fat_spiflash_mount_rw_wl(path, partition_label, &config, &s_storage_wl_handle) !=
        ESP_OK) {
        ESP_LOGW(TAG, "official Claw storage mount unavailable; runtime remains disabled");
        return false;
    }
    s_storage_mounted = true;
    log_fatfs_info(path);
    log_storage_fat_metadata();
    return true;
}

static bool mount_ramfs(void *context, const char *path, size_t max_files, size_t max_bytes) {
    ramfs_config_t config = {
        .base_path = path,
        .max_files = max_files,
        .max_bytes = max_bytes,
        .caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT,
    };

    (void)context;
    if (s_ramfs_mounted) {
        return true;
    }
    if (ramfs_register(&config) != ESP_OK) {
        ESP_LOGW(TAG, "official Claw RAMFS mount unavailable; runtime remains disabled");
        return false;
    }
    s_ramfs_mounted = true;
    ESP_LOGI(TAG, "official Claw RAMFS %s max_files=%u max_bytes=%u", path, (unsigned int)max_files,
             (unsigned int)max_bytes);
    return true;
}

static esp_err_t copy_file(const char *source, const char *destination) {
    esp_err_t result = ESP_OK;
    char buffer[512];
    size_t length;
    FILE *output = NULL;
    FILE *input = fopen(source, "rb");

    ESP_RETURN_ON_FALSE(input != NULL, ESP_FAIL, TAG, "open recovery source failed: %s", source);
    output = fopen(destination, "wb");
    if (output == NULL) {
        result = ESP_FAIL;
        goto cleanup;
    }
    while ((length = fread(buffer, 1, sizeof(buffer), input)) > 0U) {
        if (fwrite(buffer, 1, length, output) != length) {
            result = ESP_FAIL;
            break;
        }
    }
    if (ferror(input) != 0) {
        result = ESP_FAIL;
    }

cleanup:
    if (output != NULL) {
        if (fclose(output) != 0) {
            result = ESP_FAIL;
        }
    }
    if (fclose(input) != 0) {
        result = ESP_FAIL;
    }
    if (result != ESP_OK) {
        (void)remove(destination);
    }
    return result;
}

static esp_err_t recover_missing_files(const char *source_directory,
                                       const char *destination_directory, unsigned int depth) {
    esp_err_t result = ESP_OK;
    DIR *directory;
    if (depth > COMPANION_S3_ESPCLAW_RECOVERY_MAX_DEPTH) {
        ESP_LOGW(TAG, "official Claw recovery depth exceeded: %s", source_directory);
        return ESP_ERR_INVALID_SIZE;
    }
    directory = opendir(source_directory);
    if (directory == NULL) {
        ESP_LOGW(TAG, "recovery source unavailable: %s", source_directory);
        return ESP_OK;
    }
    for (;;) {
        struct dirent *entry;
        char source_path[256];
        char destination_path[256];
        struct stat source_status;
        struct stat destination_status;
        int source_length;
        int destination_length;
        bool destination_exists;

        errno = 0;
        entry = readdir(directory);
        if (entry == NULL) {
            if (errno != 0) {
                result = ESP_FAIL;
            }
            break;
        }

        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) {
            continue;
        }
        source_length =
            snprintf(source_path, sizeof(source_path), "%s/%s", source_directory, entry->d_name);
        destination_length = snprintf(destination_path, sizeof(destination_path), "%s/%s",
                                      destination_directory, entry->d_name);
        if (source_length < 0 || source_length >= (int)sizeof(source_path) ||
            destination_length < 0 || destination_length >= (int)sizeof(destination_path) ||
            stat(source_path, &source_status) != 0) {
            result = ESP_FAIL;
            continue;
        }
        errno = 0;
        destination_exists = stat(destination_path, &destination_status) == 0;
        if (!destination_exists && errno != ENOENT) {
            result = ESP_FAIL;
            continue;
        }
        if (S_ISDIR(source_status.st_mode)) {
            if (destination_exists && !S_ISDIR(destination_status.st_mode)) {
                result = ESP_FAIL;
                continue;
            }
            if (!destination_exists && mkdir(destination_path, 0777) != 0 && errno != EEXIST) {
                result = ESP_FAIL;
                continue;
            }
            if (recover_missing_files(source_path, destination_path, depth + 1U) != ESP_OK) {
                result = ESP_FAIL;
            }
        } else if (S_ISREG(source_status.st_mode)) {
            if (destination_exists) {
                if (!S_ISREG(destination_status.st_mode)) {
                    result = ESP_FAIL;
                }
                continue;
            }
            if (copy_file(source_path, destination_path) != ESP_OK) {
                result = ESP_FAIL;
            }
        } else {
            result = ESP_FAIL;
        }
    }
    if (closedir(directory) != 0) {
        result = ESP_FAIL;
    }
    return result;
}

static bool recover_data(void *context, const char *source, const char *destination) {
    const esp_err_t result = recover_missing_files(source, destination, 0U);

    (void)context;
    if (result != ESP_OK) {
        ESP_LOGW(TAG, "official Claw storage recovery incomplete");
    }
    return result == ESP_OK;
}

static bool publish_root(void *context, companion_s3_espclaw_path_root_t root, const char *path) {
    claw_path_root_t official_root;

    (void)context;
    if (root == COMPANION_S3_ESPCLAW_PATH_DATA) {
        official_root = CLAW_PATH_DATA;
    } else if (root == COMPANION_S3_ESPCLAW_PATH_SYSTEM) {
        official_root = CLAW_PATH_SYSTEM;
    } else {
        return false;
    }
    return claw_paths_set(official_root, path) == ESP_OK;
}

static bool load_official_config(app_claw_config_t *config) {
    if (!companion_s3_espclaw_provider_config_load(config, &s_provider_policy)) {
        ESP_LOGW(TAG, "official encrypted app_config unavailable; runtime remains disabled");
        return false;
    }
    ESP_LOGI(TAG, "official app_config loaded search_configured=%u",
             companion_s3_espclaw_provider_policy_has_credentials(&s_provider_policy) ? 1U : 0U);
    return true;
}

bool companion_s3_espclaw_official_start(void) {
    app_claw_config_t config = {0};
    esp_err_t start_status;
    const companion_s3_espclaw_filesystem_backend_t filesystem_backend = {
        .mount_system_read_only = mount_system_read_only,
        .mount_data_writable = mount_data_writable,
        .mount_ramfs = mount_ramfs,
        .recover_data = recover_data,
        .publish_root = publish_root,
    };

    if (s_runtime_started) {
        return true;
    }
    if (!companion_s3_espclaw_official_filesystem_start(&filesystem_backend)) {
        return false;
    }

    if (s_status_provider == NULL) {
        ESP_LOGW(TAG, "official read-only status provider is not bound");
        return false;
    }
    if (!s_companion_group_registered) {
        if (app_capabilities_register_external_group(&s_companion_external_group) != ESP_OK) {
            ESP_LOGW(TAG, "official companion_core registration failed");
            return false;
        }
        s_companion_group_registered = true;
    }
    if (!load_official_config(&config) ||
        !companion_s3_espclaw_provider_policy_apply_lua_modules(
            config.enabled_lua_modules, config.enabled_lua_modules,
            sizeof(config.enabled_lua_modules)) ||
        !config_require_group(config.enabled_cap_groups, sizeof(config.enabled_cap_groups),
                              "companion_core") ||
        /* The protected QR flow saves official WeChat credentials in
         * app_config. Keep
           its gateway enabled on every later boot so the
         * durable session becomes an
           active transport instead of an idle QR
         * status record. */
        !config_require_group(config.enabled_cap_groups, sizeof(config.enabled_cap_groups),
                              "cap_im_wechat") ||
        !config_require_group(config.llm_visible_cap_groups, sizeof(config.llm_visible_cap_groups),
                              "companion_core") ||
        !start_xiaozhi_worker()) {
        secure_clear(&config, sizeof(config));
        ESP_LOGW(TAG, "official ESP-Claw runtime failed to start");
        return false;
    }
    start_status = app_claw_start(&config);
    secure_clear(&config, sizeof(config));
    if (start_status != ESP_OK) {
        ESP_LOGW(TAG, "official ESP-Claw runtime failed to start: %s",
                 esp_err_to_name(start_status));
        return false;
    }
    s_runtime_started = true;
    ESP_LOGI(TAG, "official ESP-Claw runtime started (headless S3 adapter)");
    return true;
}

bool companion_s3_espclaw_official_attach_xiaozhi(companion_s3_xiaozhi_mcp_catalog_t *catalog) {
    return s_runtime_started && companion_s3_xiaozhi_mcp_catalog_set_official_backend(
                                    catalog, &xiaozhi_backend, &s_xiaozhi_worker);
}
