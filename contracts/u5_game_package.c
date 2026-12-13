#include "u5_game_package.h"

#include <limits.h>
#include <stddef.h>

static uint32_t companion_game_crc32_update(uint32_t crc, uint8_t byte) {
    uint32_t bit;

    crc ^= (uint32_t)byte;
    for (bit = 0U; bit < 8U; ++bit) {
        crc = ((crc & 1U) != 0U) ? ((crc >> 1U) ^ 0xEDB88320UL) : (crc >> 1U);
    }
    return crc;
}

uint32_t companion_game_crc32(const uint8_t *bytes, size_t length) {
    uint32_t crc = UINT32_MAX;
    size_t index;

    if ((bytes == NULL) || (length == 0U)) {
        return 0U;
    }
    for (index = 0U; index < length; ++index) {
        crc = companion_game_crc32_update(crc, bytes[index]);
    }
    return crc ^ UINT32_MAX;
}

size_t companion_game_opcode_width(uint8_t opcode) {
    switch (opcode) {
    case COMPANION_GAME_OP_CREATE_SPRITE:
        return 3U;
    case COMPANION_GAME_OP_DRAW_RECT:
        return 9U;
    case COMPANION_GAME_OP_DRAW_TEXT:
        return 3U;
    case COMPANION_GAME_OP_MOVE:
        return 5U;
    case COMPANION_GAME_OP_COLLISION_TEST:
        return 3U;
    case COMPANION_GAME_OP_READ_TOUCH:
        return 2U;
    case COMPANION_GAME_OP_SET_SCORE:
        return 3U;
    case COMPANION_GAME_OP_SET_TIMER:
        return 5U;
    case COMPANION_GAME_OP_BRANCH:
    case COMPANION_GAME_OP_JUMP:
        return 3U;
    case COMPANION_GAME_OP_PLAY_EFFECT:
        return 2U;
    case COMPANION_GAME_OP_END_GAME:
        return 1U;
    default:
        return 0U;
    }
}

bool companion_game_opcode_is_allowed(uint8_t opcode) {
    return companion_game_opcode_width(opcode) != 0U;
}

static bool companion_game_is_boundary(const uint8_t *program, size_t program_size, size_t target) {
    size_t offset = 0U;

    if (target >= program_size) {
        return false;
    }
    while (offset < program_size) {
        size_t width = companion_game_opcode_width(program[offset]);

        if ((width == 0U) || (width > (program_size - offset))) {
            return false;
        }
        if (offset == target) {
            return true;
        }
        offset += width;
    }
    return false;
}

static uint16_t companion_game_u16_le(const uint8_t *bytes) {
    return (uint16_t)((uint16_t)bytes[0] | ((uint16_t)bytes[1] << 8U));
}

static companion_game_status_t
companion_game_validate_branch_target(const uint8_t *program, size_t program_size, size_t offset) {
    uint16_t target = companion_game_u16_le(&program[offset + 1U]);

    return companion_game_is_boundary(program, program_size, (size_t)target)
               ? COMPANION_GAME_OK
               : COMPANION_GAME_INVALID_OPERAND;
}

companion_game_status_t companion_game_validate_program(const uint8_t *program, size_t program_size,
                                                        const companion_game_limits_t *limits) {
    size_t offset = 0U;
    uint32_t opcode_count = 0U;
    bool has_end = false;

    if ((program == NULL) || (limits == NULL) || (program_size == 0U)) {
        return COMPANION_GAME_INVALID_ARGUMENT;
    }
    if ((program_size > (size_t)COMPANION_GAME_MAX_PROGRAM_BYTES) ||
        (program_size > (size_t)limits->max_program_bytes) || (limits->max_opcode_count == 0U) ||
        (limits->max_opcode_count > COMPANION_GAME_MAX_OPCODE_COUNT)) {
        return COMPANION_GAME_LIMIT_EXCEEDED;
    }
    while (offset < program_size) {
        uint8_t opcode = program[offset];
        size_t width = companion_game_opcode_width(opcode);

        if (!companion_game_opcode_is_allowed(opcode)) {
            return COMPANION_GAME_INVALID_OPCODE;
        }
        if (width > (program_size - offset)) {
            return COMPANION_GAME_INVALID_OPERAND;
        }
        if ((opcode == COMPANION_GAME_OP_BRANCH) || (opcode == COMPANION_GAME_OP_JUMP)) {
            companion_game_status_t branch_status;

            branch_status = companion_game_validate_branch_target(program, program_size, offset);
            if (branch_status != COMPANION_GAME_OK) {
                return branch_status;
            }
        }
        if (opcode == COMPANION_GAME_OP_END_GAME) {
            has_end = true;
        }
        ++opcode_count;
        if (opcode_count > limits->max_opcode_count) {
            return COMPANION_GAME_LIMIT_EXCEEDED;
        }
        offset += width;
    }
    return has_end ? COMPANION_GAME_OK : COMPANION_GAME_MISSING_END;
}

static uint32_t companion_game_opcode_required_capability(uint8_t opcode) {
    switch (opcode) {
    case COMPANION_GAME_OP_CREATE_SPRITE:
    case COMPANION_GAME_OP_DRAW_RECT:
    case COMPANION_GAME_OP_DRAW_TEXT:
    case COMPANION_GAME_OP_MOVE:
    case COMPANION_GAME_OP_COLLISION_TEST:
        return COMPANION_GAME_CAP_SURFACE;
    case COMPANION_GAME_OP_READ_TOUCH:
        return COMPANION_GAME_CAP_TOUCH;
    case COMPANION_GAME_OP_SET_SCORE:
        return COMPANION_GAME_CAP_SCORE;
    case COMPANION_GAME_OP_SET_TIMER:
    case COMPANION_GAME_OP_BRANCH:
    case COMPANION_GAME_OP_JUMP:
        return COMPANION_GAME_CAP_TIMER;
    case COMPANION_GAME_OP_PLAY_EFFECT:
        return COMPANION_GAME_CAP_SOUND_EVENT;
    case COMPANION_GAME_OP_END_GAME:
    default:
        return 0U;
    }
}

static companion_game_status_t companion_game_validate_capabilities(const uint8_t *program,
                                                                    size_t program_size,
                                                                    uint32_t capability_mask) {
    size_t offset = 0U;

    while (offset < program_size) {
        size_t width = companion_game_opcode_width(program[offset]);
        uint32_t required = companion_game_opcode_required_capability(program[offset]);

        if ((width == 0U) || (width > (program_size - offset))) {
            return COMPANION_GAME_INVALID_OPERAND;
        }
        if ((required != 0U) && ((capability_mask & required) == 0U)) {
            return COMPANION_GAME_INVALID_CAPABILITY;
        }
        offset += width;
    }
    return COMPANION_GAME_OK;
}

static bool companion_game_digest_present(const uint8_t digest[COMPANION_GAME_DIGEST_SIZE]) {
    size_t index;

    for (index = 0U; index < COMPANION_GAME_DIGEST_SIZE; ++index) {
        if (digest[index] != 0U) {
            return true;
        }
    }
    return false;
}

static bool companion_game_timestamp_is_future(uint32_t timestamp, uint32_t now_ms) {
    uint32_t distance = timestamp - now_ms;

    return (distance != 0U) && (distance < 0x7FFFFFFFUL);
}

static bool companion_game_request_is_newer(uint32_t request_id, uint32_t last_request_id) {
    uint32_t distance = request_id - last_request_id;

    return (distance != 0U) && (distance < 0x7FFFFFFFUL);
}

companion_game_status_t
companion_game_validate(const companion_game_manifest_t *manifest, const uint8_t *program,
                        size_t program_size, const uint8_t *assets, size_t asset_size,
                        const companion_game_limits_t *limits,
                        const companion_game_validation_context_t *context) {
    uint32_t allowed_capabilities;
    companion_game_status_t program_status;

    if ((manifest == NULL) || (limits == NULL) || (context == NULL) ||
        ((program == NULL) && (program_size != 0U)) || ((assets == NULL) && (asset_size != 0U))) {
        return COMPANION_GAME_INVALID_ARGUMENT;
    }
    if (!context->authenticated) {
        return COMPANION_GAME_UNAUTHENTICATED;
    }
    if (manifest->magic != COMPANION_GAME_PACKAGE_MAGIC) {
        return COMPANION_GAME_INVALID_MAGIC;
    }
    if (manifest->protocol_version != COMPANION_GAME_PACKAGE_VERSION) {
        return COMPANION_GAME_INVALID_VERSION;
    }
    if ((manifest->package_id == 0U) || (manifest->package_version == 0U) ||
        (manifest->request_id == 0U) || (manifest->session_id == 0U)) {
        return COMPANION_GAME_INVALID_ARGUMENT;
    }
    if (!companion_game_timestamp_is_future(manifest->expires_at_ms, context->now_ms)) {
        return COMPANION_GAME_EXPIRED;
    }
    if (context->has_last_request &&
        !companion_game_request_is_newer(manifest->request_id, context->last_request_id)) {
        return COMPANION_GAME_REPLAY;
    }
    allowed_capabilities = manifest->capability_mask & COMPANION_GAME_CAP_KNOWN_MASK;
    if ((allowed_capabilities != manifest->capability_mask) ||
        ((manifest->capability_mask & COMPANION_GAME_CAP_REQUIRED_MASK) !=
         COMPANION_GAME_CAP_REQUIRED_MASK)) {
        return COMPANION_GAME_INVALID_CAPABILITY;
    }
    if ((program_size != (size_t)manifest->program_size) ||
        (asset_size != (size_t)manifest->asset_size) || (program_size == 0U) ||
        (program_size > COMPANION_GAME_MAX_PROGRAM_BYTES) ||
        (asset_size > COMPANION_GAME_MAX_ASSET_BYTES) ||
        (program_size > (size_t)limits->max_program_bytes) ||
        (asset_size > (size_t)limits->max_asset_bytes)) {
        return COMPANION_GAME_INVALID_SIZE;
    }
    if ((manifest->max_entities == 0U) || (manifest->max_entities > COMPANION_GAME_MAX_ENTITIES) ||
        (manifest->max_entities > limits->max_entities) || (manifest->max_fps == 0U) ||
        (manifest->max_fps > COMPANION_GAME_MAX_FPS) || (manifest->max_fps > limits->max_fps) ||
        (manifest->memory_budget_bytes == 0U) ||
        (manifest->memory_budget_bytes > COMPANION_GAME_MAX_MEMORY_BYTES) ||
        (manifest->memory_budget_bytes > limits->max_memory_bytes)) {
        return COMPANION_GAME_LIMIT_EXCEEDED;
    }
    if (!companion_game_digest_present(manifest->content_digest) ||
        (manifest->program_crc32 != companion_game_crc32(program, program_size)) ||
        ((asset_size != 0U) &&
         (manifest->asset_crc32 != companion_game_crc32(assets, asset_size)))) {
        return COMPANION_GAME_INVALID_HASH;
    }
    program_status = companion_game_validate_program(program, program_size, limits);
    if (program_status != COMPANION_GAME_OK) {
        return program_status;
    }
    return companion_game_validate_capabilities(program, program_size, manifest->capability_mask);
}
