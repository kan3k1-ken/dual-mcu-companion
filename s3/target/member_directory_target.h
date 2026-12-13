#ifndef COMPANION_S3_MEMBER_DIRECTORY_TARGET_H
#define COMPANION_S3_MEMBER_DIRECTORY_TARGET_H

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "member_directory.h"
#include "owner_identity_target.h"

typedef struct {
    companion_s3_member_directory_t directory;
    companion_s3_member_table_t verify_workspace;
    companion_s3_owner_identity_target_t *owner;
    void *session_context;
    bool (*next_session_id)(void *context, uint32_t *session_id);
    SemaphoreHandle_t mutex;
    StaticSemaphore_t mutex_storage;
} companion_s3_member_directory_target_t;

bool companion_s3_member_directory_target_init(
    companion_s3_member_directory_target_t *target, companion_s3_owner_identity_target_t *owner,
    bool (*next_session_id)(void *context, uint32_t *session_id), void *session_context);

bool companion_s3_member_directory_target_list(companion_s3_member_directory_target_t *target,
                                               companion_s3_member_view_t *views, size_t capacity,
                                               size_t *count, const char **reason);

const char *companion_s3_member_directory_target_create(
    companion_s3_member_directory_target_t *target, const uint8_t *name, size_t name_length,
    bool forever, int64_t expires_at_unix_ms, uint16_t permissions,
    companion_s3_member_view_t *created, char generated_pin[COMPANION_S3_MEMBER_PIN_DIGITS + 1U]);

const char *companion_s3_member_directory_target_update(
    companion_s3_member_directory_target_t *target, uint32_t member_id, const uint8_t *name,
    size_t name_length, bool forever, int64_t expires_at_unix_ms, uint16_t permissions,
    companion_s3_member_view_t *updated);

const char *companion_s3_member_directory_target_reset_pin(
    companion_s3_member_directory_target_t *target, uint32_t member_id,
    char generated_pin[COMPANION_S3_MEMBER_PIN_DIGITS + 1U], uint32_t *new_epoch);

const char *
companion_s3_member_directory_target_delete(companion_s3_member_directory_target_t *target,
                                            uint32_t member_id);

const char *companion_s3_member_directory_target_login(
    companion_s3_member_directory_target_t *target, const char *pin, size_t pin_length,
    bool wall_clock_ready, int64_t now_unix_ms, uint32_t now_ms,
    companion_s3_session_grant_t *grant, companion_s3_member_view_t *matched);

#endif
