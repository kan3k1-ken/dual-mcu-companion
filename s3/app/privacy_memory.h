#ifndef COMPANION_S3_PRIVACY_MEMORY_H
#define COMPANION_S3_PRIVACY_MEMORY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_S3_MEMORY_ENTRY_CAPACITY (8U)
#define COMPANION_S3_MEMORY_VALUE_CAPACITY (128U)

typedef enum {
    COMPANION_S3_PRIVACY_UNKNOWN = 0,
    COMPANION_S3_PRIVACY_DISABLED,
    COMPANION_S3_PRIVACY_ENABLED
} companion_s3_privacy_state_t;

typedef enum {
    COMPANION_S3_CAPTURE_CAMERA = 0,
    COMPANION_S3_CAPTURE_MICROPHONE,
    COMPANION_S3_CAPTURE_COUNT
} companion_s3_capture_t;

typedef enum {
    COMPANION_S3_CAPTURE_REJECTED = 0,
    COMPANION_S3_CAPTURE_ALLOWED
} companion_s3_capture_decision_t;

typedef struct {
    companion_s3_privacy_state_t camera;
    companion_s3_privacy_state_t microphone;
    bool camera_scope;
    bool microphone_scope;
} companion_s3_privacy_context_t;

typedef struct {
    bool present;
    uint32_t profile_id;
    uint32_t timestamp_ms;
    size_t length;
    uint8_t value[COMPANION_S3_MEMORY_VALUE_CAPACITY];
} companion_s3_memory_entry_t;

typedef struct {
    bool has_timestamp;
    uint32_t last_timestamp_ms;
    companion_s3_memory_entry_t entries[COMPANION_S3_MEMORY_ENTRY_CAPACITY];
} companion_s3_memory_t;

typedef struct {
    bool present;
    size_t length;
    uint8_t value[COMPANION_S3_MEMORY_VALUE_CAPACITY];
} companion_s3_session_context_t;

companion_s3_capture_decision_t
companion_s3_capture_allowed(const companion_s3_privacy_context_t *context,
                             companion_s3_capture_t capture);

bool companion_s3_memory_put(companion_s3_memory_t *memory, uint32_t profile_id,
                             const uint8_t *value, size_t length, uint32_t timestamp_ms,
                             bool persistent_scope);
bool companion_s3_memory_exists(const companion_s3_memory_t *memory, uint32_t profile_id);
bool companion_s3_memory_delete(companion_s3_memory_t *memory, uint32_t profile_id);
bool companion_s3_session_set(companion_s3_session_context_t *session, const uint8_t *value,
                              size_t length);
void companion_s3_session_clear(companion_s3_session_context_t *session);

#endif
