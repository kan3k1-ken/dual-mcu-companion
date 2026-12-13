#ifndef COMPANION_S3_MEMBER_DIRECTORY_H
#define COMPANION_S3_MEMBER_DIRECTORY_H

#include "administrator_pairing.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_S3_MEMBER_TABLE_VERSION (1U)
#define COMPANION_S3_MEMBER_MAX_COUNT (7U)
#define COMPANION_S3_MEMBER_NAME_BYTES (32U)
#define COMPANION_S3_MEMBER_PIN_DIGITS (4U)
#define COMPANION_S3_MEMBER_SALT_BYTES (16U)
#define COMPANION_S3_MEMBER_VERIFIER_BYTES (32U)
#define COMPANION_S3_MEMBER_MIN_EXPIRY_UNIX_MS INT64_C(1704067200000)
#define COMPANION_S3_MEMBER_MAX_EXPIRY_UNIX_MS INT64_C(4102444800000)

#define COMPANION_S3_MEMBER_PERM_CHAT (1U << 0U)
#define COMPANION_S3_MEMBER_PERM_PHOTO (1U << 1U)
#define COMPANION_S3_MEMBER_PERM_VOICE (1U << 2U)
#define COMPANION_S3_MEMBER_PERM_MOTION (1U << 3U)
#define COMPANION_S3_MEMBER_PERM_NETWORK (1U << 4U)
#define COMPANION_S3_MEMBER_PERM_SCAN (1U << 5U)
#define COMPANION_S3_MEMBER_PERM_POLICY (1U << 6U)
#define COMPANION_S3_MEMBER_PERM_ALARM (1U << 7U)
#define COMPANION_S3_MEMBER_PERM_COUNT (8U)
#define COMPANION_S3_MEMBER_PERM_ALL ((uint16_t)0x00FFU)

typedef struct {
    uint32_t id;
    uint32_t credential_epoch;
    int64_t expires_at_unix_ms;
    uint16_t permissions;
    uint8_t forever;
    uint8_t name_length;
    uint8_t name[COMPANION_S3_MEMBER_NAME_BYTES];
    uint8_t salt[COMPANION_S3_MEMBER_SALT_BYTES];
    uint8_t verifier[COMPANION_S3_MEMBER_VERIFIER_BYTES];
} companion_s3_member_slot_t;

typedef struct {
    uint32_t version;
    uint32_t next_id;
    uint32_t global_epoch;
    uint32_t reserved;
    companion_s3_member_slot_t slots[COMPANION_S3_MEMBER_MAX_COUNT];
} companion_s3_member_table_t;

typedef struct {
    uint32_t id;
    uint32_t credential_epoch;
    int64_t expires_at_unix_ms;
    uint16_t permissions;
    bool forever;
    char name[COMPANION_S3_MEMBER_NAME_BYTES + 1U];
} companion_s3_member_view_t;

typedef enum {
    COMPANION_S3_MEMBER_LOAD_EMPTY = 0,
    COMPANION_S3_MEMBER_LOAD_OK,
    COMPANION_S3_MEMBER_LOAD_ERROR
} companion_s3_member_load_result_t;

typedef struct {
    void *context;
    companion_s3_member_load_result_t (*load)(void *context, companion_s3_member_table_t *table);
    bool (*save)(void *context, const companion_s3_member_table_t *table);
    bool (*random_bytes)(void *context, uint8_t *bytes, size_t length);
    bool (*derive_pin)(void *context, const char *pin, const uint8_t *salt, uint8_t *verifier);
    bool (*pin_taken_by_owner)(void *context, const char *pin, bool *taken);
    bool (*next_session_id)(void *context, uint32_t *session_id);
} companion_s3_member_config_t;

typedef struct {
    companion_s3_member_config_t config;
    companion_s3_member_table_t table;
    bool initialized;
    bool storage_fault;
} companion_s3_member_directory_t;

bool companion_s3_member_directory_init(companion_s3_member_directory_t *directory,
                                        const companion_s3_member_config_t *config);

size_t companion_s3_member_directory_list(const companion_s3_member_directory_t *directory,
                                          companion_s3_member_view_t *views, size_t capacity);

const char *companion_s3_member_directory_create(
    companion_s3_member_directory_t *directory, const uint8_t *name, size_t name_length,
    bool forever, int64_t expires_at_unix_ms, uint16_t permissions,
    companion_s3_member_view_t *created, char generated_pin[COMPANION_S3_MEMBER_PIN_DIGITS + 1U]);

const char *companion_s3_member_directory_update(companion_s3_member_directory_t *directory,
                                                 uint32_t member_id, const uint8_t *name,
                                                 size_t name_length, bool forever,
                                                 int64_t expires_at_unix_ms, uint16_t permissions,
                                                 companion_s3_member_view_t *updated);

const char *companion_s3_member_directory_reset_pin(
    companion_s3_member_directory_t *directory, uint32_t member_id,
    char generated_pin[COMPANION_S3_MEMBER_PIN_DIGITS + 1U], uint32_t *new_epoch);

const char *companion_s3_member_directory_delete(companion_s3_member_directory_t *directory,
                                                 uint32_t member_id);

const char *companion_s3_member_directory_authenticate(
    const companion_s3_member_directory_t *directory, const char *pin, size_t pin_length,
    bool wall_clock_ready, int64_t now_unix_ms, uint32_t now_ms,
    companion_s3_session_grant_t *grant, companion_s3_member_view_t *matched);

bool companion_s3_member_directory_session_active(const companion_s3_member_directory_t *directory,
                                                  uint32_t member_id, uint32_t credential_epoch,
                                                  bool wall_clock_ready, int64_t now_unix_ms);

bool companion_s3_member_perm_from_name(const char *name, uint16_t *bit);
const char *companion_s3_member_perm_name(uint8_t bit_index);
bool companion_s3_member_parse_id(const char *text, uint32_t *member_id);

#endif
