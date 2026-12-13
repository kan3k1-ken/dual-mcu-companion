#ifndef COMPANION_S3_XIAOZHI_OPUS_AUDIO_UPLINK_H
#define COMPANION_S3_XIAOZHI_OPUS_AUDIO_UPLINK_H

#include "xiaozhi_opus_audio_bridge.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_S3_XIAOZHI_OPUS_UPLINK_QUEUE_CAPACITY (3U)

typedef bool (*companion_s3_xiaozhi_opus_encode_fn)(void *context, const int16_t *pcm,
                                                    size_t samples, uint8_t *opus,
                                                    size_t opus_capacity, size_t *opus_bytes);
typedef bool (*companion_s3_xiaozhi_opus_send_fn)(void *context, const uint8_t *opus,
                                                  size_t opus_bytes);

typedef struct {
    void *context;
    companion_s3_xiaozhi_opus_encode_fn encode;
    companion_s3_xiaozhi_opus_send_fn send;
} companion_s3_xiaozhi_opus_audio_uplink_config_t;

typedef struct {
    uint8_t bytes[COMPANION_S3_XIAOZHI_OPUS_PACKET_MAX_BYTES];
    size_t count;
} companion_s3_xiaozhi_opus_audio_packet_t;

typedef struct {
    companion_s3_xiaozhi_opus_audio_uplink_config_t config;
    companion_s3_xiaozhi_opus_audio_packet_t queue[COMPANION_S3_XIAOZHI_OPUS_UPLINK_QUEUE_CAPACITY];
    size_t head;
    size_t count;
    uint32_t dropped_frames;
    bool initialized;
} companion_s3_xiaozhi_opus_audio_uplink_t;

/* Accept exactly one 16 kHz mono 60 ms PCM frame. The owner that calls this
 * function never waits for WebSocket I/O; when full, the oldest encoded frame
 * is discarded before the new one is queued. */
bool companion_s3_xiaozhi_opus_audio_uplink_submit(companion_s3_xiaozhi_opus_audio_uplink_t *uplink,
                                                   const int16_t *pcm, size_t samples);

bool companion_s3_xiaozhi_opus_audio_uplink_init(
    companion_s3_xiaozhi_opus_audio_uplink_t *uplink,
    const companion_s3_xiaozhi_opus_audio_uplink_config_t *config);

/* Called only by the owning network task. Failed transmission retains the
 * packet so the caller can close the authenticated session fail-closed. */
bool companion_s3_xiaozhi_opus_audio_uplink_drain_one(
    companion_s3_xiaozhi_opus_audio_uplink_t *uplink);

size_t companion_s3_xiaozhi_opus_audio_uplink_pending(
    const companion_s3_xiaozhi_opus_audio_uplink_t *uplink);
uint32_t companion_s3_xiaozhi_opus_audio_uplink_dropped(
    const companion_s3_xiaozhi_opus_audio_uplink_t *uplink);

/* Discards queued packets at an authenticated session boundary while retaining
 * the initialized encoder and sender callbacks for the next session. */
void companion_s3_xiaozhi_opus_audio_uplink_reset(companion_s3_xiaozhi_opus_audio_uplink_t *uplink);

void companion_s3_xiaozhi_opus_audio_uplink_close(companion_s3_xiaozhi_opus_audio_uplink_t *uplink);

#endif
