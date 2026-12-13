#ifndef COMPANION_S3_XIAOZHI_OPUS_AUDIO_BRIDGE_H
#define COMPANION_S3_XIAOZHI_OPUS_AUDIO_BRIDGE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Xiaozhi protocol v1 uses one 60 ms, 16 kHz, mono Opus packet. RFC 6716
 * limits an encoded Opus packet to 1275 bytes and such a PCM frame is 960
 * signed 16-bit samples. */
#define COMPANION_S3_XIAOZHI_OPUS_PACKET_MAX_BYTES (1275U)
#define COMPANION_S3_XIAOZHI_PCM_FRAME_SAMPLES (960U)

typedef bool (*companion_s3_xiaozhi_opus_decode_fn)(void *context, const uint8_t *opus,
                                                    size_t opus_bytes, int16_t *pcm,
                                                    size_t pcm_capacity, size_t *decoded_samples);
typedef bool (*companion_s3_xiaozhi_pcm_write_fn)(void *context, const int16_t *pcm,
                                                  size_t samples);

typedef struct {
    void *context;
    companion_s3_xiaozhi_opus_decode_fn decode;
    companion_s3_xiaozhi_pcm_write_fn write_pcm;
} companion_s3_xiaozhi_opus_audio_bridge_config_t;

typedef struct {
    companion_s3_xiaozhi_opus_audio_bridge_config_t config;
    int16_t pcm[COMPANION_S3_XIAOZHI_PCM_FRAME_SAMPLES];
    bool initialized;
} companion_s3_xiaozhi_opus_audio_bridge_t;

bool companion_s3_xiaozhi_opus_audio_bridge_init(
    companion_s3_xiaozhi_opus_audio_bridge_t *bridge,
    const companion_s3_xiaozhi_opus_audio_bridge_config_t *config);

/* Decodes one bounded packet into caller-owned PCM without invoking the
 * output callback. This is the worker-side half of the official decode /
 * playback queue split. */
bool companion_s3_xiaozhi_opus_audio_bridge_decode(companion_s3_xiaozhi_opus_audio_bridge_t *bridge,
                                                   const uint8_t *opus, size_t opus_bytes,
                                                   int16_t *pcm, size_t pcm_capacity,
                                                   size_t *decoded_samples);

/* Writes one already decoded PCM frame through the output callback. */
bool companion_s3_xiaozhi_opus_audio_bridge_write_pcm(
    companion_s3_xiaozhi_opus_audio_bridge_t *bridge, const int16_t *pcm, size_t samples);

/* Decodes and writes one complete WebSocket binary frame. This has no
 * WebSocket, session, UART, action, identity, or I2S-channel ownership. */
bool companion_s3_xiaozhi_opus_audio_bridge_play(companion_s3_xiaozhi_opus_audio_bridge_t *bridge,
                                                 const uint8_t *opus, size_t opus_bytes);

#endif
