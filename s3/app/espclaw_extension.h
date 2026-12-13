#ifndef COMPANION_S3_ESPCLAW_EXTENSION_H
#define COMPANION_S3_ESPCLAW_EXTENSION_H

#include "companion_contracts.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_S3_ESPCLAW_EXTENSION_PROTOCOL_VERSION (1U)
#define COMPANION_S3_ESPCLAW_EXTENSION_MAX (8U)
#define COMPANION_S3_ESPCLAW_EXTENSION_DIGEST_SIZE (32U)

#define COMPANION_S3_ESPCLAW_EXTENSION_MAX_CPU_MS (1000U)
#define COMPANION_S3_ESPCLAW_EXTENSION_MAX_STORAGE_BYTES (1048576U)
#define COMPANION_S3_ESPCLAW_EXTENSION_MAX_NETWORK_REQUESTS (32U)
#define COMPANION_S3_ESPCLAW_EXTENSION_MAX_NETWORK_BYTES (262144U)
#define COMPANION_S3_ESPCLAW_EXTENSION_MAX_AUDIO_MS (120000U)
#define COMPANION_S3_ESPCLAW_EXTENSION_MAX_UI_BYTES (131072U)
#define COMPANION_S3_ESPCLAW_EXTENSION_MAX_CONCURRENT_CALLS (2U)

/* These are high-level service capabilities. No raw peripheral capability is
 * defined intentionally; adding a bit here is an API/security change. */
#define COMPANION_S3_ESPCLAW_EXTENSION_CAP_STATUS (1UL << 0U)
#define COMPANION_S3_ESPCLAW_EXTENSION_CAP_ENVIRONMENT (1UL << 1U)
#define COMPANION_S3_ESPCLAW_EXTENSION_CAP_PROFILE_AFFECT (1UL << 2U)
#define COMPANION_S3_ESPCLAW_EXTENSION_CAP_PHOTO (1UL << 3U)
#define COMPANION_S3_ESPCLAW_EXTENSION_CAP_PERCEPTION (1UL << 4U)
#define COMPANION_S3_ESPCLAW_EXTENSION_CAP_AUDIO_INPUT (1UL << 5U)
#define COMPANION_S3_ESPCLAW_EXTENSION_CAP_SPEAK (1UL << 6U)
#define COMPANION_S3_ESPCLAW_EXTENSION_CAP_UI (1UL << 7U)
#define COMPANION_S3_ESPCLAW_EXTENSION_CAP_STORAGE_READ (1UL << 8U)
#define COMPANION_S3_ESPCLAW_EXTENSION_CAP_STORAGE_WRITE (1UL << 9U)
#define COMPANION_S3_ESPCLAW_EXTENSION_CAP_NETWORK (1UL << 10U)
#define COMPANION_S3_ESPCLAW_EXTENSION_CAP_LOCAL_AI (1UL << 11U)
#define COMPANION_S3_ESPCLAW_EXTENSION_CAP_ONLINE_AI (1UL << 12U)
#define COMPANION_S3_ESPCLAW_EXTENSION_CAP_EVENTS (1UL << 13U)
#define COMPANION_S3_ESPCLAW_EXTENSION_CAP_TIMER (1UL << 14U)
#define COMPANION_S3_ESPCLAW_EXTENSION_CAP_GAME (1UL << 15U)
#define COMPANION_S3_ESPCLAW_EXTENSION_CAP_OTA_STAGE (1UL << 16U)
#define COMPANION_S3_ESPCLAW_EXTENSION_CAP_HIGH_LEVEL_INTENT (1UL << 17U)
#define COMPANION_S3_ESPCLAW_EXTENSION_CAP_KNOWN_MASK                                              \
    (COMPANION_S3_ESPCLAW_EXTENSION_CAP_STATUS | COMPANION_S3_ESPCLAW_EXTENSION_CAP_ENVIRONMENT |  \
     COMPANION_S3_ESPCLAW_EXTENSION_CAP_PROFILE_AFFECT |                                           \
     COMPANION_S3_ESPCLAW_EXTENSION_CAP_PHOTO | COMPANION_S3_ESPCLAW_EXTENSION_CAP_PERCEPTION |    \
     COMPANION_S3_ESPCLAW_EXTENSION_CAP_AUDIO_INPUT | COMPANION_S3_ESPCLAW_EXTENSION_CAP_SPEAK |   \
     COMPANION_S3_ESPCLAW_EXTENSION_CAP_UI | COMPANION_S3_ESPCLAW_EXTENSION_CAP_STORAGE_READ |     \
     COMPANION_S3_ESPCLAW_EXTENSION_CAP_STORAGE_WRITE |                                            \
     COMPANION_S3_ESPCLAW_EXTENSION_CAP_NETWORK | COMPANION_S3_ESPCLAW_EXTENSION_CAP_LOCAL_AI |    \
     COMPANION_S3_ESPCLAW_EXTENSION_CAP_ONLINE_AI | COMPANION_S3_ESPCLAW_EXTENSION_CAP_EVENTS |    \
     COMPANION_S3_ESPCLAW_EXTENSION_CAP_TIMER | COMPANION_S3_ESPCLAW_EXTENSION_CAP_GAME |          \
     COMPANION_S3_ESPCLAW_EXTENSION_CAP_OTA_STAGE |                                                \
     COMPANION_S3_ESPCLAW_EXTENSION_CAP_HIGH_LEVEL_INTENT)

/* The extension surface is a closed operation catalogue. Values are copied
 * into a fixed-size request; no operation accepts a script, URL, credential,
 * file handle, pointer or raw peripheral handle. */
#define COMPANION_S3_ESPCLAW_EXTENSION_MAX_PAYLOAD_BYTES (128U)
#define COMPANION_S3_ESPCLAW_EXTENSION_MAX_TEXT_BYTES (96U)
#define COMPANION_S3_ESPCLAW_EXTENSION_STORAGE_KEY_COUNT (8U)

typedef enum {
    COMPANION_S3_ESPCLAW_OPERATION_NONE = 0,
    COMPANION_S3_ESPCLAW_OPERATION_STATUS_READ = 1,
    COMPANION_S3_ESPCLAW_OPERATION_ENVIRONMENT_READ,
    COMPANION_S3_ESPCLAW_OPERATION_PROFILE_AFFECT_READ,
    COMPANION_S3_ESPCLAW_OPERATION_PHOTO_REQUEST,
    COMPANION_S3_ESPCLAW_OPERATION_PERCEPTION_SUMMARY,
    COMPANION_S3_ESPCLAW_OPERATION_AUDIO_INPUT_CAPTURE,
    COMPANION_S3_ESPCLAW_OPERATION_SPEAK_TEXT,
    COMPANION_S3_ESPCLAW_OPERATION_UI_SET_STATE,
    COMPANION_S3_ESPCLAW_OPERATION_UI_OPEN_CONSOLE,
    COMPANION_S3_ESPCLAW_OPERATION_UI_CLOSE_CONSOLE,
    COMPANION_S3_ESPCLAW_OPERATION_STORAGE_READ,
    COMPANION_S3_ESPCLAW_OPERATION_STORAGE_WRITE,
    COMPANION_S3_ESPCLAW_OPERATION_NETWORK_STATUS,
    COMPANION_S3_ESPCLAW_OPERATION_LOCAL_AI_QUERY,
    COMPANION_S3_ESPCLAW_OPERATION_ONLINE_AI_QUERY,
    COMPANION_S3_ESPCLAW_OPERATION_EVENT_PUBLISH,
    COMPANION_S3_ESPCLAW_OPERATION_TIMER_SCHEDULE,
    COMPANION_S3_ESPCLAW_OPERATION_GAME_INSTALL,
    COMPANION_S3_ESPCLAW_OPERATION_GAME_START,
    COMPANION_S3_ESPCLAW_OPERATION_GAME_PAUSE,
    COMPANION_S3_ESPCLAW_OPERATION_GAME_RESUME,
    COMPANION_S3_ESPCLAW_OPERATION_GAME_STOP,
    COMPANION_S3_ESPCLAW_OPERATION_OTA_STAGE,
    COMPANION_S3_ESPCLAW_OPERATION_U5_INTENT_HANDOFF,
    COMPANION_S3_ESPCLAW_OPERATION_COUNT
} companion_s3_espclaw_operation_t;

typedef enum {
    COMPANION_S3_ESPCLAW_EXTENSION_DECLARED_SERVICE = 0,
    COMPANION_S3_ESPCLAW_EXTENSION_NATIVE_CODE,
    COMPANION_S3_ESPCLAW_EXTENSION_SCRIPT,
    COMPANION_S3_ESPCLAW_EXTENSION_EXECUTION_KIND_COUNT
} companion_s3_espclaw_extension_execution_kind_t;

typedef enum {
    COMPANION_S3_ESPCLAW_EXTENSION_EMPTY = 0,
    COMPANION_S3_ESPCLAW_EXTENSION_INSTALLED,
    COMPANION_S3_ESPCLAW_EXTENSION_ENABLED,
    COMPANION_S3_ESPCLAW_EXTENSION_DISABLED,
    COMPANION_S3_ESPCLAW_EXTENSION_REVOKED,
    COMPANION_S3_ESPCLAW_EXTENSION_FAULTED
} companion_s3_espclaw_extension_state_t;

typedef enum {
    COMPANION_S3_ESPCLAW_EXTENSION_OK = 0,
    COMPANION_S3_ESPCLAW_EXTENSION_INVALID_ARGUMENT,
    COMPANION_S3_ESPCLAW_EXTENSION_NOT_INITIALIZED,
    COMPANION_S3_ESPCLAW_EXTENSION_AUTH_REQUIRED,
    COMPANION_S3_ESPCLAW_EXTENSION_ADMIN_REQUIRED,
    COMPANION_S3_ESPCLAW_EXTENSION_MANIFEST_REJECTED,
    COMPANION_S3_ESPCLAW_EXTENSION_SLOT_FULL,
    COMPANION_S3_ESPCLAW_EXTENSION_ALREADY_EXISTS,
    COMPANION_S3_ESPCLAW_EXTENSION_NOT_FOUND,
    COMPANION_S3_ESPCLAW_EXTENSION_NOT_ENABLED,
    COMPANION_S3_ESPCLAW_EXTENSION_CAPABILITY_REJECTED,
    COMPANION_S3_ESPCLAW_EXTENSION_REPLAY,
    COMPANION_S3_ESPCLAW_EXTENSION_QUOTA_EXCEEDED,
    COMPANION_S3_ESPCLAW_EXTENSION_EXPIRED,
    COMPANION_S3_ESPCLAW_EXTENSION_INTENT_REJECTED,
    COMPANION_S3_ESPCLAW_EXTENSION_PAYLOAD_REJECTED,
    COMPANION_S3_ESPCLAW_EXTENSION_OWNER_REQUIRED,
    COMPANION_S3_ESPCLAW_EXTENSION_OWNER_REJECTED,
    COMPANION_S3_ESPCLAW_EXTENSION_OWNER_FAULT,
    COMPANION_S3_ESPCLAW_EXTENSION_INVALID_STATE
} companion_s3_espclaw_extension_reason_t;

typedef struct {
    uint32_t cpu_ms;
    uint32_t storage_read_bytes;
    uint32_t storage_write_bytes;
    uint32_t network_requests;
    uint32_t network_bytes;
    uint32_t audio_ms;
    uint32_t ui_bytes;
    uint16_t max_concurrent_calls;
} companion_s3_espclaw_extension_quota_t;

typedef struct {
    uint16_t protocol_version;
    uint8_t execution_kind;
    uint8_t reserved;
    uint32_t extension_id;
    uint32_t version;
    uint32_t requested_capabilities;
    uint32_t member_capabilities;
    uint32_t expires_at_ms;
    bool signature_verified;
    uint8_t content_digest[COMPANION_S3_ESPCLAW_EXTENSION_DIGEST_SIZE];
    companion_s3_espclaw_extension_quota_t quota;
} companion_s3_espclaw_extension_manifest_t;

typedef struct {
    bool authenticated;
    companion_role_t role;
    uint32_t session_id;
    uint32_t now_ms;
} companion_s3_espclaw_extension_session_t;

typedef struct {
    uint32_t extension_id;
    uint32_t request_id;
    uint32_t now_ms;
    uint32_t capability;
    uint16_t operation;
    uint16_t payload_length;
    uint8_t payload[COMPANION_S3_ESPCLAW_EXTENSION_MAX_PAYLOAD_BYTES];
    companion_s3_espclaw_extension_quota_t usage;
    companion_intent_t intent;
    bool requires_u5;
    /* The privacy/permission owner must admit camera or microphone access
     * before a generic extension may consume those sensitive services. */
    bool privacy_admitted;
} companion_s3_espclaw_extension_request_t;

typedef struct {
    uint32_t extension_id;
    uint32_t extension_version;
    uint32_t session_id;
    uint32_t request_id;
    uint32_t capability;
    uint16_t operation;
    uint32_t expires_at_ms;
} companion_s3_espclaw_extension_token_t;

/* This is the only object passed to a service owner. It contains no pointers
 * to code, files, buffers or peripherals. */
typedef struct {
    uint32_t extension_id;
    uint32_t request_id;
    uint32_t capability;
    uint16_t operation;
    uint16_t payload_length;
    uint8_t payload[COMPANION_S3_ESPCLAW_EXTENSION_MAX_PAYLOAD_BYTES];
    companion_intent_t intent;
    bool requires_u5;
} companion_s3_espclaw_extension_service_request_t;

typedef struct {
    bool accepted;
    companion_s3_espclaw_extension_reason_t reason;
    companion_s3_espclaw_extension_token_t token;
    companion_s3_espclaw_extension_service_request_t service_request;
} companion_s3_espclaw_extension_result_t;

/* Returns the one capability owned by an operation, or zero for an unknown
 * operation. This is a pure closed-world lookup used by admission and router
 * dispatch; callers must not infer capability ownership from user text. */
uint32_t companion_s3_espclaw_extension_operation_capability(uint16_t operation);

/* Validates the fixed payload contract for one closed-world operation. The
 * payload is a copied value, never a path, URL, credential, pointer or code
 * blob. */
bool companion_s3_espclaw_extension_operation_payload_valid(uint16_t operation, uint16_t length,
                                                            const uint8_t *payload);

typedef enum {
    COMPANION_S3_ESPCLAW_EXTENSION_OWNER_OK = 0,
    COMPANION_S3_ESPCLAW_EXTENSION_OWNER_CALL_REJECTED,
    COMPANION_S3_ESPCLAW_EXTENSION_OWNER_CALL_FAULT
} companion_s3_espclaw_extension_owner_result_t;

typedef companion_s3_espclaw_extension_owner_result_t (*companion_s3_espclaw_extension_owner_fn)(
    void *context, const companion_s3_espclaw_extension_token_t *token,
    const companion_s3_espclaw_extension_service_request_t *request);

typedef struct {
    companion_s3_espclaw_extension_manifest_t manifest;
    companion_s3_espclaw_extension_quota_t remaining;
    companion_s3_espclaw_extension_state_t state;
    uint32_t last_session_id;
    uint32_t last_request_id;
    uint16_t active_calls;
    uint8_t fault_count;
    bool has_last_request;
} companion_s3_espclaw_extension_slot_t;

typedef struct {
    companion_s3_espclaw_extension_slot_t slots[COMPANION_S3_ESPCLAW_EXTENSION_MAX];
    bool initialized;
} companion_s3_espclaw_extension_manager_t;

/* Pure manifest admission. Signature/hash verification is owned by the
 * transport/security layer; this function only accepts its verified fact. */
bool companion_s3_espclaw_extension_manifest_valid(
    const companion_s3_espclaw_extension_manifest_t *manifest, uint32_t now_ms);

bool companion_s3_espclaw_extension_manager_init(companion_s3_espclaw_extension_manager_t *manager);

companion_s3_espclaw_extension_reason_t
companion_s3_espclaw_extension_install(companion_s3_espclaw_extension_manager_t *manager,
                                       const companion_s3_espclaw_extension_manifest_t *manifest,
                                       const companion_s3_espclaw_extension_session_t *session);

companion_s3_espclaw_extension_reason_t
companion_s3_espclaw_extension_set_enabled(companion_s3_espclaw_extension_manager_t *manager,
                                           uint32_t extension_id, bool enabled,
                                           const companion_s3_espclaw_extension_session_t *session);

companion_s3_espclaw_extension_reason_t
companion_s3_espclaw_extension_revoke(companion_s3_espclaw_extension_manager_t *manager,
                                      uint32_t extension_id,
                                      const companion_s3_espclaw_extension_session_t *session);

companion_s3_espclaw_extension_state_t
companion_s3_espclaw_extension_state(const companion_s3_espclaw_extension_manager_t *manager,
                                     uint32_t extension_id);

companion_s3_espclaw_extension_result_t
companion_s3_espclaw_extension_submit(companion_s3_espclaw_extension_manager_t *manager,
                                      const companion_s3_espclaw_extension_session_t *session,
                                      const companion_s3_espclaw_extension_request_t *request,
                                      companion_s3_espclaw_extension_owner_fn owner,
                                      void *owner_context);

#endif
