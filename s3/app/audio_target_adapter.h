#ifndef COMPANION_S3_AUDIO_TARGET_ADAPTER_H
#define COMPANION_S3_AUDIO_TARGET_ADAPTER_H

#include <stdbool.h>

typedef enum {
    COMPANION_S3_AUDIO_TARGET_UNBOUND = 0,
    COMPANION_S3_AUDIO_TARGET_BOUND,
    COMPANION_S3_AUDIO_TARGET_READY,
    COMPANION_S3_AUDIO_TARGET_ACTIVE,
    COMPANION_S3_AUDIO_TARGET_FAULT
} companion_s3_audio_target_state_t;

typedef bool (*companion_s3_audio_create_channels_fn)(void *context, void **rx, void **tx);
typedef bool (*companion_s3_audio_channel_fn)(void *context, void *channel);

typedef struct {
    companion_s3_audio_create_channels_fn create_channels;
    companion_s3_audio_channel_fn init_rx;
    companion_s3_audio_channel_fn init_tx;
    companion_s3_audio_channel_fn enable_rx;
    companion_s3_audio_channel_fn enable_tx;
    companion_s3_audio_channel_fn disable_rx;
    companion_s3_audio_channel_fn disable_tx;
    companion_s3_audio_channel_fn delete_channel;
} companion_s3_audio_target_ops_t;

typedef struct {
    companion_s3_audio_target_state_t state;
    const companion_s3_audio_target_ops_t *ops;
    void *context;
    void *rx_channel;
    void *tx_channel;
} companion_s3_audio_target_adapter_t;

bool companion_s3_audio_target_bind(companion_s3_audio_target_adapter_t *adapter,
                                    const companion_s3_audio_target_ops_t *ops, void *context);
bool companion_s3_audio_target_prepare(companion_s3_audio_target_adapter_t *adapter);
bool companion_s3_audio_target_start(companion_s3_audio_target_adapter_t *adapter);
bool companion_s3_audio_target_stop(companion_s3_audio_target_adapter_t *adapter);
bool companion_s3_audio_target_deinit(companion_s3_audio_target_adapter_t *adapter);

#endif
