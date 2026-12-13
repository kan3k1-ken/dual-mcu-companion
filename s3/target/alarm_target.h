#ifndef COMPANION_S3_ALARM_TARGET_H
#define COMPANION_S3_ALARM_TARGET_H

#include "alarm_service.h"
#include "sd_storage_backend.h"

#include <stdatomic.h>

/* Bind before the LAN listener starts. The shared storage owner also guards
 * voice/model uploads. No task is created. */
bool companion_s3_alarm_target_init(companion_s3_storage_target_adapter_t *storage,
                                    companion_s3_sd_storage_backend_t *backend,
                                    atomic_bool *resource_busy);

/* Nonblocking task-context lock. Release before playback or sending HTTP. */
companion_s3_alarm_service_t *companion_s3_alarm_target_lock(void);
void companion_s3_alarm_target_unlock(void);

#endif
