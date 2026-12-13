#ifndef COMPANION_S3_XIAOZHI_PROVISIONING_H
#define COMPANION_S3_XIAOZHI_PROVISIONING_H

#include "xiaozhi_websocket_target.h"

#include <stdbool.h>

/* The Xiaozhi record is intentionally separate from Wi-Fi and the
 * OpenAI-compatible provider records. These functions perform no connection. */
bool companion_s3_xiaozhi_provisioning_init(void);
bool companion_s3_xiaozhi_provisioning_load(companion_s3_xiaozhi_target_t *target);
bool companion_s3_xiaozhi_provisioning_store(const companion_s3_xiaozhi_session_config_t *config);
bool companion_s3_xiaozhi_provisioning_clear(void);

#endif
