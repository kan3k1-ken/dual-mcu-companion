#include "privacy_memory.h"

static bool timestamp_is_monotonic(const companion_s3_memory_t *memory, uint32_t timestamp_ms) {
    if (memory->has_timestamp && (timestamp_ms - memory->last_timestamp_ms) >= 0x7FFFFFFFU) {
        return false;
    }
    return true;
}

static bool byte_is_continuation(uint8_t byte) { return byte >= 0x80U && byte <= 0xBFU; }

static bool is_valid_utf8(const uint8_t *value, size_t length) {
    size_t index = 0U;
    while (index < length) {
        uint8_t first = value[index];
        if (first <= 0x7FU) {
            ++index;
        } else if (first >= 0xC2U && first <= 0xDFU && index + 1U < length &&
                   byte_is_continuation(value[index + 1U])) {
            index += 2U;
        } else if (first == 0xE0U && index + 2U < length && value[index + 1U] >= 0xA0U &&
                   value[index + 1U] <= 0xBFU && byte_is_continuation(value[index + 2U])) {
            index += 3U;
        } else if (((first >= 0xE1U && first <= 0xECU) || (first >= 0xEEU && first <= 0xEFU)) &&
                   index + 2U < length && byte_is_continuation(value[index + 1U]) &&
                   byte_is_continuation(value[index + 2U])) {
            index += 3U;
        } else if (first == 0xEDU && index + 2U < length && value[index + 1U] >= 0x80U &&
                   value[index + 1U] <= 0x9FU && byte_is_continuation(value[index + 2U])) {
            index += 3U;
        } else if (first == 0xF0U && index + 3U < length && value[index + 1U] >= 0x90U &&
                   value[index + 1U] <= 0xBFU && byte_is_continuation(value[index + 2U]) &&
                   byte_is_continuation(value[index + 3U])) {
            index += 4U;
        } else if (first >= 0xF1U && first <= 0xF3U && index + 3U < length &&
                   byte_is_continuation(value[index + 1U]) &&
                   byte_is_continuation(value[index + 2U]) &&
                   byte_is_continuation(value[index + 3U])) {
            index += 4U;
        } else if (first == 0xF4U && index + 3U < length && value[index + 1U] >= 0x80U &&
                   value[index + 1U] <= 0x8FU && byte_is_continuation(value[index + 2U]) &&
                   byte_is_continuation(value[index + 3U])) {
            index += 4U;
        } else {
            return false;
        }
    }
    return true;
}

static void copy_bytes(uint8_t *destination, const uint8_t *source, size_t length) {
    for (size_t index = 0U; index < length; ++index) {
        destination[index] = source[index];
    }
}

static void clear_bytes(uint8_t *bytes, size_t length) {
    for (size_t index = 0U; index < length; ++index) {
        bytes[index] = 0U;
    }
}

companion_s3_capture_decision_t
companion_s3_capture_allowed(const companion_s3_privacy_context_t *context,
                             companion_s3_capture_t capture) {
    if (context == NULL || capture < COMPANION_S3_CAPTURE_CAMERA ||
        capture >= COMPANION_S3_CAPTURE_COUNT) {
        return COMPANION_S3_CAPTURE_REJECTED;
    }
    if (capture == COMPANION_S3_CAPTURE_CAMERA) {
        return context->camera == COMPANION_S3_PRIVACY_ENABLED && context->camera_scope
                   ? COMPANION_S3_CAPTURE_ALLOWED
                   : COMPANION_S3_CAPTURE_REJECTED;
    }
    return context->microphone == COMPANION_S3_PRIVACY_ENABLED && context->microphone_scope
               ? COMPANION_S3_CAPTURE_ALLOWED
               : COMPANION_S3_CAPTURE_REJECTED;
}

static companion_s3_memory_entry_t *find_entry(companion_s3_memory_t *memory, uint32_t profile_id) {
    for (size_t index = 0U; index < COMPANION_S3_MEMORY_ENTRY_CAPACITY; ++index) {
        if (memory->entries[index].present && memory->entries[index].profile_id == profile_id) {
            return &memory->entries[index];
        }
    }
    return NULL;
}

static companion_s3_memory_entry_t *find_free_entry(companion_s3_memory_t *memory) {
    for (size_t index = 0U; index < COMPANION_S3_MEMORY_ENTRY_CAPACITY; ++index) {
        if (!memory->entries[index].present) {
            return &memory->entries[index];
        }
    }
    return NULL;
}

bool companion_s3_memory_put(companion_s3_memory_t *memory, uint32_t profile_id,
                             const uint8_t *value, size_t length, uint32_t timestamp_ms,
                             bool persistent_scope) {
    if (memory == NULL || value == NULL || length == 0U ||
        length > COMPANION_S3_MEMORY_VALUE_CAPACITY || !persistent_scope || profile_id == 0U ||
        !is_valid_utf8(value, length) || !timestamp_is_monotonic(memory, timestamp_ms)) {
        return false;
    }

    companion_s3_memory_entry_t *entry = find_entry(memory, profile_id);
    if (entry == NULL) {
        entry = find_free_entry(memory);
    }
    if (entry == NULL) {
        return false;
    }

    copy_bytes(entry->value, value, length);
    clear_bytes(&entry->value[length], sizeof(entry->value) - length);
    entry->profile_id = profile_id;
    entry->timestamp_ms = timestamp_ms;
    entry->length = length;
    entry->present = true;
    memory->last_timestamp_ms = timestamp_ms;
    memory->has_timestamp = true;
    return true;
}

bool companion_s3_memory_exists(const companion_s3_memory_t *memory, uint32_t profile_id) {
    if (memory == NULL || profile_id == 0U) {
        return false;
    }
    for (size_t index = 0U; index < COMPANION_S3_MEMORY_ENTRY_CAPACITY; ++index) {
        if (memory->entries[index].present && memory->entries[index].profile_id == profile_id) {
            return true;
        }
    }
    return false;
}

bool companion_s3_memory_delete(companion_s3_memory_t *memory, uint32_t profile_id) {
    companion_s3_memory_entry_t *entry = memory == NULL ? NULL : find_entry(memory, profile_id);
    if (entry == NULL) {
        return false;
    }
    clear_bytes(entry->value, sizeof(entry->value));
    entry->present = false;
    entry->profile_id = 0U;
    entry->timestamp_ms = 0U;
    entry->length = 0U;
    return true;
}

bool companion_s3_session_set(companion_s3_session_context_t *session, const uint8_t *value,
                              size_t length) {
    if (session == NULL || value == NULL || length == 0U ||
        length > COMPANION_S3_MEMORY_VALUE_CAPACITY || !is_valid_utf8(value, length)) {
        return false;
    }
    copy_bytes(session->value, value, length);
    clear_bytes(&session->value[length], sizeof(session->value) - length);
    session->length = length;
    session->present = true;
    return true;
}

void companion_s3_session_clear(companion_s3_session_context_t *session) {
    if (session != NULL) {
        clear_bytes(session->value, sizeof(session->value));
        session->length = 0U;
        session->present = false;
    }
}
