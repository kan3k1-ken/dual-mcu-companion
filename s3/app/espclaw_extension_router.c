#include "espclaw_extension_router.h"

#include <stddef.h>
#include <string.h>

static bool capability_index(uint32_t capability, size_t *index) {
    size_t bit = 0U;
    uint32_t value = capability;

    if (index == NULL || value == 0U || (value & (value - 1U)) != 0U ||
        (value & ~COMPANION_S3_ESPCLAW_EXTENSION_CAP_KNOWN_MASK) != 0U ||
        value == COMPANION_S3_ESPCLAW_EXTENSION_CAP_HIGH_LEVEL_INTENT) {
        return false;
    }
    while (value > 1U) {
        value >>= 1U;
        ++bit;
    }
    if (bit >= COMPANION_S3_ESPCLAW_EXTENSION_ROUTER_CAPACITY) {
        return false;
    }
    *index = bit;
    return true;
}

bool companion_s3_espclaw_extension_router_init(companion_s3_espclaw_extension_router_t *router) {
    if (router == NULL) {
        return false;
    }
    (void)memset(router, 0, sizeof(*router));
    router->initialized = true;
    return true;
}

bool companion_s3_espclaw_extension_router_bind(companion_s3_espclaw_extension_router_t *router,
                                                uint32_t capability,
                                                companion_s3_espclaw_extension_owner_fn owner,
                                                void *owner_context) {
    size_t index;

    if (router == NULL || !router->initialized || (owner == NULL && owner_context != NULL) ||
        !capability_index(capability, &index)) {
        return false;
    }
    router->owners[index] = owner;
    router->contexts[index] = owner_context;
    if (owner == NULL) {
        router->bound_capabilities &= ~capability;
    } else {
        router->bound_capabilities |= capability;
    }
    return true;
}

bool companion_s3_espclaw_extension_router_is_bound(
    const companion_s3_espclaw_extension_router_t *router, uint32_t capability) {
    size_t index;

    return router != NULL && router->initialized && capability_index(capability, &index) &&
           (router->bound_capabilities & capability) != 0U && router->owners[index] != NULL;
}

companion_s3_espclaw_extension_owner_result_t companion_s3_espclaw_extension_router_dispatch(
    void *context, const companion_s3_espclaw_extension_token_t *token,
    const companion_s3_espclaw_extension_service_request_t *request) {
    companion_s3_espclaw_extension_router_t *router = context;
    size_t index;

    if (router == NULL || !router->initialized || token == NULL || request == NULL ||
        token->extension_id == 0U || token->session_id == 0U || token->extension_version == 0U ||
        token->expires_at_ms == 0U || token->request_id != request->request_id ||
        token->extension_id != request->extension_id || token->capability != request->capability ||
        token->operation != request->operation ||
        companion_s3_espclaw_extension_operation_capability(request->operation) !=
            request->capability ||
        !companion_s3_espclaw_extension_operation_payload_valid(
            request->operation, request->payload_length, request->payload) ||
        !capability_index(request->capability, &index) || router->owners[index] == NULL) {
        return COMPANION_S3_ESPCLAW_EXTENSION_OWNER_CALL_REJECTED;
    }
    return router->owners[index](router->contexts[index], token, request);
}
