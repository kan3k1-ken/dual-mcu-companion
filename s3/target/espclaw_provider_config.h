#ifndef COMPANION_S3_ESPCLAW_PROVIDER_CONFIG_H
#define COMPANION_S3_ESPCLAW_PROVIDER_CONFIG_H

#include <stdbool.h>

#include "app_claw.h"
#include "espclaw_provider_policy.h"

#ifdef __cplusplus
extern "C" {
#endif

bool companion_s3_espclaw_provider_config_load(app_claw_config_t *config,
                                               companion_s3_espclaw_provider_policy_t *policy);

#ifdef __cplusplus
}
#endif

#endif
