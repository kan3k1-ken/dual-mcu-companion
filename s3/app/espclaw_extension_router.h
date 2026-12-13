#ifndef COMPANION_S3_ESPCLAW_EXTENSION_ROUTER_H
#define COMPANION_S3_ESPCLAW_EXTENSION_ROUTER_H

#include "espclaw_extension.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_S3_ESPCLAW_EXTENSION_ROUTER_CAPACITY (32U)

/* The router is the target-owned service boundary for the generic ESP-Claw
 * extension sandbox. It routes only one approved capability at a time. The
 * U5 high-level-intent capability is deliberately excluded: the Agent owner
 * handles that path before this router and emits the canonical U5 frame. */
typedef struct {
    companion_s3_espclaw_extension_owner_fn owners[COMPANION_S3_ESPCLAW_EXTENSION_ROUTER_CAPACITY];
    void *contexts[COMPANION_S3_ESPCLAW_EXTENSION_ROUTER_CAPACITY];
    uint32_t bound_capabilities;
    bool initialized;
} companion_s3_espclaw_extension_router_t;

bool companion_s3_espclaw_extension_router_init(companion_s3_espclaw_extension_router_t *router);

/* Pass NULL/NULL to unbind a capability. Binding a compound mask, an unknown
 * bit or HIGH_LEVEL_INTENT is rejected. */
bool companion_s3_espclaw_extension_router_bind(companion_s3_espclaw_extension_router_t *router,
                                                uint32_t capability,
                                                companion_s3_espclaw_extension_owner_fn owner,
                                                void *owner_context);

bool companion_s3_espclaw_extension_router_is_bound(
    const companion_s3_espclaw_extension_router_t *router, uint32_t capability);

/* This function is passed to the existing Agent runtime as its extension
 * owner. It validates the immutable token/request pairing before dispatching
 * to the capability-specific owner. */
companion_s3_espclaw_extension_owner_result_t companion_s3_espclaw_extension_router_dispatch(
    void *context, const companion_s3_espclaw_extension_token_t *token,
    const companion_s3_espclaw_extension_service_request_t *request);

#endif
