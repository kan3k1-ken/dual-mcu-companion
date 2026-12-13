#include "audio_rx_arbiter.h"

#include <string.h>

static bool owner_valid(companion_s3_audio_rx_owner_t owner) {
    return owner == COMPANION_S3_AUDIO_RX_OWNER_ESP_SR ||
           owner == COMPANION_S3_AUDIO_RX_OWNER_XIAOZHI;
}

bool companion_s3_audio_rx_arbiter_init(companion_s3_audio_rx_arbiter_t *arbiter) {
    if (arbiter == NULL) {
        return false;
    }
    (void)memset(arbiter, 0, sizeof(*arbiter));
    atomic_init(&arbiter->owner, COMPANION_S3_AUDIO_RX_OWNER_NONE);
    arbiter->initialized = true;
    return true;
}

bool companion_s3_audio_rx_arbiter_try_acquire(companion_s3_audio_rx_arbiter_t *arbiter,
                                               companion_s3_audio_rx_owner_t owner) {
    uint_fast8_t expected = COMPANION_S3_AUDIO_RX_OWNER_NONE;

    return arbiter != NULL && arbiter->initialized && owner_valid(owner) &&
           atomic_compare_exchange_strong_explicit(&arbiter->owner, &expected, owner,
                                                   memory_order_acq_rel, memory_order_acquire);
}

bool companion_s3_audio_rx_arbiter_release(companion_s3_audio_rx_arbiter_t *arbiter,
                                           companion_s3_audio_rx_owner_t owner) {
    uint_fast8_t expected = owner;

    return arbiter != NULL && arbiter->initialized && owner_valid(owner) &&
           atomic_compare_exchange_strong_explicit(&arbiter->owner, &expected,
                                                   COMPANION_S3_AUDIO_RX_OWNER_NONE,
                                                   memory_order_release, memory_order_relaxed);
}

companion_s3_audio_rx_owner_t
companion_s3_audio_rx_arbiter_owner(const companion_s3_audio_rx_arbiter_t *arbiter) {
    if (arbiter == NULL || !arbiter->initialized) {
        return COMPANION_S3_AUDIO_RX_OWNER_NONE;
    }
    return (companion_s3_audio_rx_owner_t)atomic_load_explicit(&arbiter->owner,
                                                               memory_order_acquire);
}
