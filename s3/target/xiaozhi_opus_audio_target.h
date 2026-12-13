#ifndef COMPANION_S3_XIAOZHI_OPUS_AUDIO_TARGET_H
#define COMPANION_S3_XIAOZHI_OPUS_AUDIO_TARGET_H

#include "i2s_audio_backend.h"
#include "xiaozhi_opus_audio_bridge.h"

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_S3_XIAOZHI_TTS_DECODE_QUEUE_CAPACITY (20U)
#define COMPANION_S3_XIAOZHI_TTS_PLAYBACK_QUEUE_CAPACITY (2U)
/* xTaskCreateWithCaps() takes stack depth in bytes. Keep the decoder generous
 * for esp-opus and match the official S3 AudioOutputTask's 2048 * 2 words with
 * an equivalent 16384-byte output budget before the local I2S call chain. */
#define COMPANION_S3_XIAOZHI_TTS_DECODE_TASK_STACK_BYTES (24576U)
#define COMPANION_S3_XIAOZHI_TTS_OUTPUT_TASK_STACK_BYTES (16384U)

typedef struct {
    uint16_t count;
    uint32_t generation;
    uint8_t bytes[COMPANION_S3_XIAOZHI_OPUS_PACKET_MAX_BYTES];
} companion_s3_xiaozhi_tts_opus_packet_t;

typedef struct {
    uint16_t count;
    uint32_t generation;
    int16_t samples[COMPANION_S3_XIAOZHI_PCM_FRAME_SAMPLES];
} companion_s3_xiaozhi_tts_pcm_frame_t;

typedef struct {
    companion_s3_i2s_audio_backend_t *audio;
    companion_s3_xiaozhi_opus_audio_bridge_t bridge;
    void *decoder;
    QueueHandle_t decode_queue;
    QueueHandle_t playback_queue;
    SemaphoreHandle_t queue_mutex;
    SemaphoreHandle_t decoder_mutex;
    SemaphoreHandle_t playback_mutex;
    TaskHandle_t decode_task;
    TaskHandle_t output_task;
    atomic_bool tasks_running;
    atomic_uint_fast32_t playback_generation;
    atomic_uint_fast32_t received_packets;
    atomic_uint_fast32_t decode_dropped_packets;
    atomic_uint_fast32_t playback_dropped_packets;
    bool initialized;
} companion_s3_xiaozhi_opus_audio_target_t;

/* Creates one 16 kHz mono, 60 ms Opus decoder plus the official bounded
 * decode/playback worker pipeline. The target has no WebSocket, microphone,
 * intent, UART, or profile lifecycle authority. */
bool companion_s3_xiaozhi_opus_audio_target_init(companion_s3_xiaozhi_opus_audio_target_t *target,
                                                 companion_s3_i2s_audio_backend_t *audio);

/* Enqueues one complete binary TTS packet without decoding or touching I2S.
 * A full queue is a bounded packet drop and still returns true so the owning
 * WebSocket session is not torn down by output backpressure. */
bool companion_s3_xiaozhi_opus_audio_target_on_audio(void *context, const uint8_t *opus,
                                                     size_t opus_bytes);

/* Clears queued TTS data and resets decoder generation at a Xiaozhi session
 * boundary. It does not stop the worker tasks. */
void companion_s3_xiaozhi_opus_audio_target_reset(void *context);

void companion_s3_xiaozhi_opus_audio_target_deinit(
    companion_s3_xiaozhi_opus_audio_target_t *target);

#endif
