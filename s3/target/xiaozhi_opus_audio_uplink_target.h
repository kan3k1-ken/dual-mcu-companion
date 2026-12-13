#ifndef COMPANION_S3_XIAOZHI_OPUS_AUDIO_UPLINK_TARGET_H
#define COMPANION_S3_XIAOZHI_OPUS_AUDIO_UPLINK_TARGET_H

#include "audio_rx_arbiter.h"
#include "i2s_audio_backend.h"
#include "xiaozhi_opus_audio_uplink.h"
#include "xiaozhi_wake_audio_cache.h"
#include "xiaozhi_websocket_target.h"

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

#include <stdatomic.h>
#include <stdint.h>

/* Match the pinned Xiaozhi wake encoder's 4096 * 6 stack allocation. The IDF
 * xTaskCreateWithCaps API expresses this depth in bytes. */
#define COMPANION_S3_XIAOZHI_WAKE_ENCODE_TASK_STACK_BYTES (4096U * 6U)
#define COMPANION_S3_XIAOZHI_WAKE_ENCODE_QUEUE_CAPACITY (3U)

/* Match the ordinary AudioService Opus task stack: 2048 * 12 words. */
#define COMPANION_S3_XIAOZHI_OPUS_UPLINK_TASK_STACK_WORDS (24576U)

typedef enum {
    XIAOZHI_WAKE_WAIT,
    XIAOZHI_WAKE_SENT,
    XIAOZHI_WAKE_FAILED,
} xiaozhi_wake_progress_t;

typedef enum {
    XIAOZHI_WAKE_IDLE,
    XIAOZHI_WAKE_PREROLL,
    XIAOZHI_WAKE_START,
    XIAOZHI_WAKE_CONFIRM,
} xiaozhi_wake_phase_t;

typedef struct {
    companion_s3_i2s_audio_backend_t *audio;
    companion_s3_xiaozhi_target_t *websocket;
    companion_s3_xiaozhi_opus_audio_uplink_t uplink;
    void *encoder;
    StaticQueue_t encoded_queue_control;
    uint8_t encoded_queue_storage[COMPANION_S3_XIAOZHI_OPUS_UPLINK_QUEUE_CAPACITY *
                                  sizeof(companion_s3_xiaozhi_opus_audio_packet_t)];
    QueueHandle_t encoded_queue;
    QueueHandle_t wake_encoded_queue;
    TaskHandle_t capture_task;
    TaskHandle_t wake_encode_task;
    companion_s3_xiaozhi_wake_audio_cache_t wake_audio_snapshot;
    xiaozhi_wake_phase_t wake_phase;
    uint32_t wake_epoch;
    uint32_t wake_listen_starts;
    size_t wake_packets;
    companion_s3_audio_rx_arbiter_t *audio_rx_arbiter;
    atomic_bool session_active;
    atomic_uint_fast32_t session_epoch;
    atomic_bool wake_encode_cancel;
    atomic_bool wake_encode_success;
    uint32_t capture_failures;
    uint32_t capture_packets;
    bool initialized;
} companion_s3_xiaozhi_opus_audio_uplink_target_t;

/* Creates the encoder and fixed queues but does not start capture. The S3
 * network/main task must explicitly activate the session after Xiaozhi's
 * authenticated control session has reached an Opus-accepting state. */
bool companion_s3_xiaozhi_opus_audio_uplink_target_init(
    companion_s3_xiaozhi_opus_audio_uplink_target_t *target,
    companion_s3_i2s_audio_backend_t *audio, companion_s3_xiaozhi_target_t *websocket,
    companion_s3_audio_rx_arbiter_t *audio_rx_arbiter);

/* May be called only by the S3 control/network owner. Deactivation advances
 * the epoch; the capture task resets its encoder and drops queued audio before
 * a later session can capture or send data. */
void companion_s3_xiaozhi_opus_audio_uplink_target_set_session_active(
    companion_s3_xiaozhi_opus_audio_uplink_target_t *target, bool active);

bool companion_s3_xiaozhi_opus_audio_uplink_target_is_session_active(
    const companion_s3_xiaozhi_opus_audio_uplink_target_t *target);

/* Called only by the same network/main owner that polls the WebSocket. It
 * sends at most one already encoded packet and never reads I2S or encodes. */
bool companion_s3_xiaozhi_opus_audio_uplink_target_drain_one(
    companion_s3_xiaozhi_opus_audio_uplink_target_t *target);

/* Advances at most one transmission per service tick. The encoder works on
 * its own PCM snapshot so local recognition can continue or reset on cancel. */
xiaozhi_wake_progress_t companion_s3_xiaozhi_opus_audio_uplink_target_step_wake(
    companion_s3_xiaozhi_opus_audio_uplink_target_t *target, companion_s3_xiaozhi_target_t *ws,
    companion_s3_xiaozhi_wake_audio_cache_t *cache, bool requested, const char *wake_word,
    uint32_t now_ms);

void companion_s3_xiaozhi_opus_audio_uplink_target_deinit(
    companion_s3_xiaozhi_opus_audio_uplink_target_t *target);

#endif
