#include "game_policy.h"

#include <stddef.h>

companion_game_status_t
companion_u5_game_policy_accept(const companion_game_manifest_t *manifest, const uint8_t *program,
                                size_t program_size, const uint8_t *assets, size_t asset_size,
                                companion_u5_game_policy_context_t *context) {
    companion_game_validation_context_t validation;
    companion_game_status_t status;

    if (context == NULL) {
        return COMPANION_GAME_INVALID_ARGUMENT;
    }
    validation.now_ms = context->now_ms;
    validation.last_request_id = context->last_request_id;
    validation.has_last_request = context->has_last_request;
    validation.authenticated = context->authenticated;
    status = companion_game_validate(manifest, program, program_size, assets, asset_size,
                                     &context->limits, &validation);
    if (status == COMPANION_GAME_OK) {
        context->last_request_id = manifest->request_id;
        context->has_last_request = true;
    }
    return status;
}
