#ifndef COMPANION_U5_GAME_PACKAGE_H
#define COMPANION_U5_GAME_PACKAGE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_GAME_PACKAGE_MAGIC (0x31474D43UL) /* "CMG1" little-endian */
#define COMPANION_GAME_PACKAGE_VERSION (1U)
#define COMPANION_GAME_MAX_PROGRAM_BYTES (16384U)
#define COMPANION_GAME_MAX_ASSET_BYTES (65536U)
#define COMPANION_GAME_MAX_ENTITIES (64U)
#define COMPANION_GAME_MAX_FPS (30U)
#define COMPANION_GAME_MAX_MEMORY_BYTES (65536U)
#define COMPANION_GAME_MAX_OPCODE_COUNT (4096U)
#define COMPANION_GAME_DIGEST_SIZE (32U)

typedef enum {
    COMPANION_GAME_OP_CREATE_SPRITE = 1,
    COMPANION_GAME_OP_DRAW_RECT,
    COMPANION_GAME_OP_DRAW_TEXT,
    COMPANION_GAME_OP_MOVE,
    COMPANION_GAME_OP_COLLISION_TEST,
    COMPANION_GAME_OP_READ_TOUCH,
    COMPANION_GAME_OP_SET_SCORE,
    COMPANION_GAME_OP_SET_TIMER,
    COMPANION_GAME_OP_BRANCH,
    COMPANION_GAME_OP_JUMP,
    COMPANION_GAME_OP_PLAY_EFFECT,
    COMPANION_GAME_OP_END_GAME
} companion_game_opcode_t;

#define COMPANION_GAME_CAP_SURFACE (1UL << 0U)
#define COMPANION_GAME_CAP_TOUCH (1UL << 1U)
#define COMPANION_GAME_CAP_TIMER (1UL << 2U)
#define COMPANION_GAME_CAP_SCORE (1UL << 3U)
#define COMPANION_GAME_CAP_SOUND_EVENT (1UL << 4U)
#define COMPANION_GAME_CAP_KNOWN_MASK                                                              \
    (COMPANION_GAME_CAP_SURFACE | COMPANION_GAME_CAP_TOUCH | COMPANION_GAME_CAP_TIMER |            \
     COMPANION_GAME_CAP_SCORE | COMPANION_GAME_CAP_SOUND_EVENT)
#define COMPANION_GAME_CAP_REQUIRED_MASK                                                           \
    (COMPANION_GAME_CAP_SURFACE | COMPANION_GAME_CAP_TOUCH | COMPANION_GAME_CAP_TIMER)

typedef enum {
    COMPANION_GAME_OK = 0,
    COMPANION_GAME_INVALID_ARGUMENT,
    COMPANION_GAME_INVALID_MAGIC,
    COMPANION_GAME_INVALID_VERSION,
    COMPANION_GAME_INVALID_CAPABILITY,
    COMPANION_GAME_INVALID_SIZE,
    COMPANION_GAME_INVALID_OPCODE,
    COMPANION_GAME_INVALID_OPERAND,
    COMPANION_GAME_MISSING_END,
    COMPANION_GAME_INVALID_HASH,
    COMPANION_GAME_UNAUTHENTICATED,
    COMPANION_GAME_EXPIRED,
    COMPANION_GAME_REPLAY,
    COMPANION_GAME_LIMIT_EXCEEDED
} companion_game_status_t;

typedef struct {
    uint32_t magic;
    uint16_t protocol_version;
    uint16_t reserved;
    uint32_t package_id;
    uint32_t package_version;
    uint32_t request_id;
    uint32_t session_id;
    uint32_t expires_at_ms;
    uint32_t capability_mask;
    uint32_t program_size;
    uint32_t asset_size;
    uint32_t max_entities;
    uint32_t max_fps;
    uint32_t memory_budget_bytes;
    uint32_t program_crc32;
    uint32_t asset_crc32;
    uint8_t content_digest[COMPANION_GAME_DIGEST_SIZE];
} companion_game_manifest_t;

typedef struct {
    uint32_t max_program_bytes;
    uint32_t max_asset_bytes;
    uint32_t max_entities;
    uint32_t max_fps;
    uint32_t max_memory_bytes;
    uint32_t max_opcode_count;
} companion_game_limits_t;

typedef struct {
    uint32_t now_ms;
    uint32_t last_request_id;
    bool has_last_request;
    bool authenticated;
} companion_game_validation_context_t;

/**
 * Owner: package contract. Computes CRC-32/ISO-HDLC over caller-owned bytes. Return/error:
 * returns zero for NULL/empty input or the CRC for a non-empty buffer. Call context: task or
 * host-test; not an ISR. Blocking/timeout: none; no allocation or I/O.
 */
uint32_t companion_game_crc32(const uint8_t *bytes, size_t length);

/** Owner: package contract. Returns the fixed encoded width of one opcode, including its opcode
 * byte, or zero for an unknown opcode. Call context: task or host-test; no blocking/I/O. */
size_t companion_game_opcode_width(uint8_t opcode);

/** Owner: U5 package policy. Returns true only for the fixed game opcode allowlist. */
bool companion_game_opcode_is_allowed(uint8_t opcode);

/**
 * Owner: U5 package policy. Validates a complete fixed-bytecode program without allocation.
 * Valid input: non-NULL program and a board-profile limits object. Return/error: a stable status;
 * unknown/truncated instructions, invalid branch targets, opcode-count overflow and missing END
 * are rejected. Call context: task or host-test; not an ISR. Blocking/timeout: bounded by the
 * declared program size and opcode limit.
 */
companion_game_status_t companion_game_validate_program(const uint8_t *program, size_t program_size,
                                                        const companion_game_limits_t *limits);

/**
 * Owner: U5 package policy. Validates manifest, program, assets and authenticated request
 * metadata before staging. It does not install, render, access peripherals or mutate the replay
 * context. Valid input: all pointers required for non-empty regions and a complete policy context.
 * Return/error: COMPANION_GAME_OK only when every field, quota, hash, capability, expiry and
 * replay check passes. Call context: task or host-test; not an ISR. Blocking/timeout: bounded by
 * declared program and asset sizes; no allocation or I/O.
 */
companion_game_status_t companion_game_validate(const companion_game_manifest_t *manifest,
                                                const uint8_t *program, size_t program_size,
                                                const uint8_t *assets, size_t asset_size,
                                                const companion_game_limits_t *limits,
                                                const companion_game_validation_context_t *context);

#endif
