#include "xiaozhi_activation_system_info.h"

#include <stdio.h>
#include <string.h>

static bool json_string_safe(const char *value) {
    size_t index;

    if (value == NULL || value[0] == '\0') {
        return false;
    }
    for (index = 0U; value[index] != '\0'; ++index) {
        const unsigned char character = (unsigned char)value[index];
        if (character < 0x20U || character == '"' || character == '\\') {
            return false;
        }
    }
    return true;
}

bool companion_s3_xiaozhi_system_info_build(const companion_s3_xiaozhi_system_info_t *info,
                                            char *json, size_t json_capacity, size_t *json_bytes) {
    int written;

    if (info == NULL || json == NULL || json_capacity < 2U || json_bytes == NULL ||
        !json_string_safe(info->mac_address) || !json_string_safe(info->uuid) ||
        !json_string_safe(info->chip_model_name) || !json_string_safe(info->application_name) ||
        !json_string_safe(info->application_version) ||
        !json_string_safe(info->application_compile_time) || !json_string_safe(info->idf_version) ||
        !json_string_safe(info->application_elf_sha256)) {
        return false;
    }
    written =
        snprintf(json, json_capacity,
                 "{\"version\":2,\"language\":\"zh-CN\",\"flash_size\":%u,\"psram_size\":%u,"
                 "\"minimum_free_heap_size\":\"%u\",\"mac_address\":\"%s\",\"uuid\":\"%s\","
                 "\"chip_model_name\":\"%s\",\"chip_info\":{\"model\":%u,\"cores\":%u,"
                 "\"revision\":%u,\"features\":%u},\"application\":{\"name\":\"%s\","
                 "\"version\":\"%s\",\"compile_time\":\"%s\",\"idf_version\":\"%s\","
                 "\"elf_sha256\":\"%s\"}}",
                 (unsigned)info->flash_size_bytes, (unsigned)info->psram_size_bytes,
                 (unsigned)info->minimum_free_heap_bytes, info->mac_address, info->uuid,
                 info->chip_model_name, (unsigned)info->chip_model, (unsigned)info->chip_cores,
                 (unsigned)info->chip_revision, (unsigned)info->chip_features,
                 info->application_name, info->application_version, info->application_compile_time,
                 info->idf_version, info->application_elf_sha256);
    if (written <= 0 || (size_t)written >= json_capacity) {
        return false;
    }
    *json_bytes = (size_t)written;
    return true;
}
