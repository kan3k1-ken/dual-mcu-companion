#ifndef COMPANION_S3_XIAOZHI_WAKE_AUDIO_PREROLL_H
#define COMPANION_S3_XIAOZHI_WAKE_AUDIO_PREROLL_H

#include "xiaozhi_opus_audio_bridge.h"
#include "xiaozhi_wake_audio_cache.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef bool (*companion_s3_xiaozhi_wake_audio_encode_fn)(void *context, const int16_t *pcm,
                                                          size_t samples, uint8_t *opus,
                                                          size_t opus_capacity, size_t *opus_bytes);
typedef bool (*companion_s3_xiaozhi_wake_audio_send_fn)(void *context, const uint8_t *opus,
                                                        size_t opus_bytes);

/* Encodes every complete official 60 ms frame in the cache and hands each
 * packet to emit. The cache is cleared after success or a failed encode/emit,
 * and emitted_frames reports only packets that were handed to emit. This is
 * the worker-side stage used by the target; emit does not own the transport. */
bool companion_s3_xiaozhi_wake_audio_preroll_encode(
    companion_s3_xiaozhi_wake_audio_cache_t *cache,
    companion_s3_xiaozhi_wake_audio_encode_fn encode, companion_s3_xiaozhi_wake_audio_send_fn emit,
    void *context, size_t *emitted_frames);

/* Encodes and sends every complete official 60 ms frame in the cache. This
 * compatibility wrapper is kept for hardware-independent callers that already
 * own the transport send callback. */
bool companion_s3_xiaozhi_wake_audio_preroll_send(companion_s3_xiaozhi_wake_audio_cache_t *cache,
                                                  companion_s3_xiaozhi_wake_audio_encode_fn encode,
                                                  companion_s3_xiaozhi_wake_audio_send_fn send,
                                                  void *context, size_t *sent_frames);

#endif
