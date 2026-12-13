#ifndef COMPANION_U5_GAME_POLICY_H
#define COMPANION_U5_GAME_POLICY_H

#include "u5_game_package.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    companion_game_limits_t limits;
    uint32_t now_ms;
    uint32_t last_request_id;
    bool has_last_request;
    bool authenticated;
} companion_u5_game_policy_context_t;

/**
 * Owner: U5 game policy task. Validates and commits one package request to the policy replay
 * context. Valid input: complete immutable package regions and a serialized policy context.
 * Return/error: COMPANION_GAME_OK commits only the request ID; any rejection leaves the context
 * unchanged. Call context: task or host-test; not ISR. Blocking/timeout: bounded, no
 * I/O/allocation.
 */
companion_game_status_t
companion_u5_game_policy_accept(const companion_game_manifest_t *manifest, const uint8_t *program,
                                size_t program_size, const uint8_t *assets, size_t asset_size,
                                companion_u5_game_policy_context_t *context);

#endif
