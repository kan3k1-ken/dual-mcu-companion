#ifndef COMPANION_S3_XIAOZHI_INTERACTION_TARGET_ADAPTER_H
#define COMPANION_S3_XIAOZHI_INTERACTION_TARGET_ADAPTER_H

#include "xiaozhi_interaction_service.h"
#include "xiaozhi_websocket_target.h"

#include <stdbool.h>

typedef struct {
    companion_s3_xiaozhi_target_t *target;
    bool initialized;
} companion_s3_xiaozhi_interaction_target_adapter_t;

bool companion_s3_xiaozhi_interaction_target_adapter_init(
    companion_s3_xiaozhi_interaction_target_adapter_t *adapter,
    companion_s3_xiaozhi_target_t *target);

companion_s3_xiaozhi_interaction_callbacks_t
companion_s3_xiaozhi_interaction_target_adapter_callbacks(
    companion_s3_xiaozhi_interaction_target_adapter_t *adapter,
    bool (*authorize)(void *context, const companion_s3_session_grant_t *grant,
                      bool require_administrator),
    void *authorization_context);

#endif
