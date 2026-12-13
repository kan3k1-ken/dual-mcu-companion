#ifndef COMPANION_S3_ESPCLAW_PROVIDER_PROVISIONING_TARGET_H
#define COMPANION_S3_ESPCLAW_PROVIDER_PROVISIONING_TARGET_H

#include "espclaw_provider_provisioning_request.h"

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Reads only presence facts from the pinned official app_config mapping.
 * Secret values never leave this target adapter. */
bool companion_s3_espclaw_provider_provisioning_target_init(
    companion_s3_espclaw_provider_status_t *status);

/* Main-loop-only mutations use the pinned official app_config load/save path.
 * A partial save failure is reported as failure and moves the owner to fault. */
bool companion_s3_espclaw_provider_provisioning_target_store(
    void *context, const companion_s3_espclaw_provider_request_t *request,
    companion_s3_espclaw_provider_status_t *status);
bool companion_s3_espclaw_provider_provisioning_target_clear(
    void *context, companion_s3_espclaw_provider_status_t *status);

#ifdef __cplusplus
}
#endif

#endif
