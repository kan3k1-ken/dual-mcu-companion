#ifndef COMPANION_S3_COTA_RECONNECT_H
#define COMPANION_S3_COTA_RECONNECT_H
#include "s3_cota_session_owner.h"
typedef bool (*companion_s3_cota_reconcile_fn)(void *);
typedef struct {
    uint32_t since_ms, delay_ms;
    bool waiting;
} companion_s3_cota_reconnect_t;
/* Serialized owner only; zero-initialize. Callback must revoke ephemeral read
 * grants, preserve/reconcile durable state, and prove a drained stream boundary.
 * False defers without resetting parser or starting a handshake. No hardware
 * reset, no new task and no automatic retry of business operations. */
bool companion_s3_cota_reconnect_poll(companion_s3_cota_reconnect_t *,
                                      companion_s3_cota_session_owner_t *, uint32_t now_ms,
                                      companion_s3_cota_reconcile_fn, void *);
#endif
