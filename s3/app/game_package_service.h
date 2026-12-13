#ifndef COMPANION_S3_GAME_PACKAGE_SERVICE_H
#define COMPANION_S3_GAME_PACKAGE_SERVICE_H

#include "companion_contracts.h"
#include "u5_game_protocol.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    COMPANION_S3_GAME_ACTION_INSTALL = 1,
    COMPANION_S3_GAME_ACTION_START,
    COMPANION_S3_GAME_ACTION_PAUSE,
    COMPANION_S3_GAME_ACTION_RESUME,
    COMPANION_S3_GAME_ACTION_STOP
} companion_s3_game_action_t;

typedef enum {
    COMPANION_S3_GAME_OK = 0,
    COMPANION_S3_GAME_INVALID_ARGUMENT,
    COMPANION_S3_GAME_NOT_AUTHENTICATED,
    COMPANION_S3_GAME_ADMIN_REQUIRED,
    COMPANION_S3_GAME_REPLAY,
    COMPANION_S3_GAME_PACKAGE_REJECTED,
    COMPANION_S3_GAME_FRAME_REJECTED,
    COMPANION_S3_GAME_PAYLOAD_TOO_LARGE
} companion_s3_game_reason_t;

typedef struct {
    bool authenticated;
    companion_role_t role;
    uint32_t session_id;
    uint32_t request_id;
    uint32_t now_ms;
    companion_s3_game_action_t action;
    uint32_t package_id;
    uint32_t package_version;
    uint32_t expires_at_ms;
    uint32_t capability_mask;
    uint32_t max_entities;
    uint32_t max_fps;
    uint32_t memory_budget_bytes;
    const uint8_t *program;
    size_t program_size;
    const uint8_t *assets;
    size_t asset_size;
    uint8_t content_digest[COMPANION_GAME_DIGEST_SIZE];
} companion_s3_game_request_t;

typedef bool (*companion_s3_game_frame_sink_fn)(void *context, const uint8_t *frame,
                                                size_t frame_length, uint32_t request_id);

typedef struct {
    bool accepted;
    companion_s3_game_reason_t reason;
    companion_game_status_t package_status;
    uint32_t frames_emitted;
} companion_s3_game_result_t;

typedef struct {
    companion_s3_game_frame_sink_fn sink;
    void *sink_context;
    companion_game_limits_t limits;
    companion_game_validation_context_t validation;
    uint32_t next_sequence;
    bool initialized;
} companion_s3_game_package_service_t;

/** Owner: S3 guarded capability layer; no hardware or raw UART access. */
bool companion_s3_game_package_service_init(companion_s3_game_package_service_t *service,
                                            companion_s3_game_frame_sink_fn sink,
                                            void *sink_context,
                                            const companion_game_limits_t *limits);

/**
 * Owner: S3 Claw capability gateway. Normalized WeChat/PWA/Xiaozhi requests only. INSTALL is
 * administrator-only; lifecycle requests require an authenticated member/admin. The service
 * emits only the bounded game protocol and commits replay state after the sink accepts all
 * frames. It does not execute Lua, access SD/GPIO/UART, or authorize physical actions.
 */
companion_s3_game_result_t
companion_s3_game_package_service_submit(companion_s3_game_package_service_t *service,
                                         const companion_s3_game_request_t *request);

#endif
