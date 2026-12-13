#include "s3_cota_reconnect.h"
#include <limits.h>
bool companion_s3_cota_reconnect_poll(companion_s3_cota_reconnect_t *r,
                                      companion_s3_cota_session_owner_t *owner, uint32_t now_ms,
                                      companion_s3_cota_reconcile_fn reconcile, void *context) {
    if (r == NULL || owner == NULL || !owner->initialized || reconcile == NULL)
        return false;
    if (!companion_s3_cota_session_owner_needs_recovery(owner)) {
        if (companion_s3_cota_session_owner_state(owner) == COMPANION_S3_COTA_SESSION_ESTABLISHED)
            *r = (companion_s3_cota_reconnect_t){0};
        return false;
    }
    if (!r->waiting) {
        r->waiting = true;
        r->since_ms = now_ms;
        if (r->delay_ms == 0U)
            r->delay_ms = 1000U;
        return false;
    }
    uint32_t elapsed = now_ms - r->since_ms;
    if (elapsed > (uint32_t)INT32_MAX) {
        r->since_ms = now_ms;
        return false;
    }
    if (elapsed < r->delay_ms || !reconcile(context))
        return false;
    r->since_ms = now_ms;
    if (r->delay_ms < 8000U)
        r->delay_ms *= 2U;
    return companion_s3_cota_session_owner_begin(owner);
}
