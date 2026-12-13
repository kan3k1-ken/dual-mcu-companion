#ifndef COMPANION_S3_COTA_PROBE_H
#define COMPANION_S3_COTA_PROBE_H
#include "s3_cota_session_owner.h"
typedef struct {
    uint8_t session[16];
    uint32_t since_ms, observed_ms, sequence;
    bool armed, pending, verified;
} companion_s3_cota_probe_t;
typedef enum {
    COMPANION_S3_COTA_PROBE_IDLE,
    COMPANION_S3_COTA_PROBE_SENT,
    COMPANION_S3_COTA_PROBE_VERIFIED,
    COMPANION_S3_COTA_PROBE_RECOVERY
} companion_s3_cota_probe_result_t;
/* Zero initialize; one serialized caller after session poll, before starting
 * business requests. Uses owner's local clock, no blocking/allocation. Takes
 * only its own response; never consumes a business response. allow_new
 * gates new probes only, not pending responses. A successful probe
 * proves session liveness only. Caller revokes read grants on recovery. */
companion_s3_cota_probe_result_t companion_s3_cota_probe_poll(companion_s3_cota_probe_t *,
                                                              companion_s3_cota_session_owner_t *,
                                                              bool allow_new);
#endif
