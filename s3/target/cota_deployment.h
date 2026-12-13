#ifndef COMPANION_S3_COTA_DEPLOYMENT_H
#define COMPANION_S3_COTA_DEPLOYMENT_H

#include "ota_target_backend.h"

typedef struct {
    uint8_t digests[3][32];
    uint8_t present_mask;
    uint8_t factory_mac[6];
} companion_cota_native_roots_t;

/* SDK public boot roots/identity copied through purpose-scoped block reads
 * into RAM; revoked, unreadable, zero and erased digests fail closed.
 * Diagnostic alone never initializes deployment, maps NVS or grants authority. */
bool companion_cota_deployment_read_native_roots(companion_cota_native_roots_t *out);

/* Call once in app_main before publishing OTA services. Validates existing
 * keys/maps once; no record/mount/key creation or repair occurs. */
bool companion_cota_deployment_init(void);

/* Fresh native security, identity, mapped-key and signed-application reads.
 * Startup-authenticated immutable bytes avoid allocating crypto in OTA gates. */
bool companion_cota_deployment_read_facts(companion_s3_ota_target_facts_t *facts);

#endif
