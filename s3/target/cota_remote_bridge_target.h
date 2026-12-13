#ifndef COTA_REMOTE_BRIDGE_TARGET_H
#define COTA_REMOTE_BRIDGE_TARGET_H
#include "s3_cota_pair_auth.h"
#include <stdbool.h>
/* Normal optional outbound transport. It cannot create an administrator grant.
 * Called only by the serialized LAN lifecycle owner; fixed pair stays read-only. */
bool companion_cota_remote_bridge_start(const s3_cota_pair_record_t *pair);
void companion_cota_remote_bridge_stop(void);
#endif
