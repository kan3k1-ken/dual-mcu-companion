#ifndef COMPANION_S3_AUDIO_RX_ARBITER_H
#define COMPANION_S3_AUDIO_RX_ARBITER_H

#include <stdbool.h>
#include <stdatomic.h>

typedef enum {
    COMPANION_S3_AUDIO_RX_OWNER_NONE = 0,
    COMPANION_S3_AUDIO_RX_OWNER_ESP_SR,
    COMPANION_S3_AUDIO_RX_OWNER_XIAOZHI,
} companion_s3_audio_rx_owner_t;

typedef struct {
    atomic_uint_fast8_t owner;
    bool initialized;
} companion_s3_audio_rx_arbiter_t;

bool companion_s3_audio_rx_arbiter_init(companion_s3_audio_rx_arbiter_t *arbiter);
bool companion_s3_audio_rx_arbiter_try_acquire(companion_s3_audio_rx_arbiter_t *arbiter,
                                               companion_s3_audio_rx_owner_t owner);
bool companion_s3_audio_rx_arbiter_release(companion_s3_audio_rx_arbiter_t *arbiter,
                                           companion_s3_audio_rx_owner_t owner);
companion_s3_audio_rx_owner_t
companion_s3_audio_rx_arbiter_owner(const companion_s3_audio_rx_arbiter_t *arbiter);

#endif
