#include "audio_target_adapter.h"

#include <stddef.h>
#include <string.h>

static bool valid_ops(const companion_s3_audio_target_ops_t *ops) {
    return ops != NULL && ops->create_channels != NULL && ops->init_rx != NULL &&
           ops->init_tx != NULL && ops->enable_rx != NULL && ops->enable_tx != NULL &&
           ops->disable_rx != NULL && ops->disable_tx != NULL && ops->delete_channel != NULL;
}

static void clear_channels(companion_s3_audio_target_adapter_t *adapter) {
    adapter->rx_channel = NULL;
    adapter->tx_channel = NULL;
}

bool companion_s3_audio_target_bind(companion_s3_audio_target_adapter_t *adapter,
                                    const companion_s3_audio_target_ops_t *ops, void *context) {
    if (adapter == NULL || !valid_ops(ops)) {
        return false;
    }
    (void)memset(adapter, 0, sizeof(*adapter));
    adapter->ops = ops;
    adapter->context = context;
    adapter->state = COMPANION_S3_AUDIO_TARGET_BOUND;
    return true;
}

bool companion_s3_audio_target_prepare(companion_s3_audio_target_adapter_t *adapter) {
    if (adapter == NULL || adapter->ops == NULL ||
        adapter->state != COMPANION_S3_AUDIO_TARGET_BOUND) {
        return false;
    }
    if (!adapter->ops->create_channels(adapter->context, &adapter->rx_channel,
                                       &adapter->tx_channel) ||
        adapter->rx_channel == NULL || adapter->tx_channel == NULL) {
        if (adapter->rx_channel != NULL) {
            (void)adapter->ops->delete_channel(adapter->context, adapter->rx_channel);
        }
        if (adapter->tx_channel != NULL) {
            (void)adapter->ops->delete_channel(adapter->context, adapter->tx_channel);
        }
        clear_channels(adapter);
        return false;
    }
    /* ESP-IDF makes the later initialized paired standard-mode channel the
     * duplex slave. Keep TX first so it remains the SCLK/WS clock master for
     * the shared INMP441/MAX98357A bus. */
    if (!adapter->ops->init_tx(adapter->context, adapter->tx_channel) ||
        !adapter->ops->init_rx(adapter->context, adapter->rx_channel)) {
        (void)adapter->ops->delete_channel(adapter->context, adapter->rx_channel);
        (void)adapter->ops->delete_channel(adapter->context, adapter->tx_channel);
        clear_channels(adapter);
        return false;
    }
    adapter->state = COMPANION_S3_AUDIO_TARGET_READY;
    return true;
}

bool companion_s3_audio_target_start(companion_s3_audio_target_adapter_t *adapter) {
    if (adapter == NULL || adapter->ops == NULL ||
        adapter->state != COMPANION_S3_AUDIO_TARGET_READY) {
        return false;
    }
    if (!adapter->ops->enable_rx(adapter->context, adapter->rx_channel)) {
        return false;
    }
    if (!adapter->ops->enable_tx(adapter->context, adapter->tx_channel)) {
        (void)adapter->ops->disable_rx(adapter->context, adapter->rx_channel);
        return false;
    }
    adapter->state = COMPANION_S3_AUDIO_TARGET_ACTIVE;
    return true;
}

bool companion_s3_audio_target_stop(companion_s3_audio_target_adapter_t *adapter) {
    bool tx_ok;
    bool rx_ok;
    if (adapter == NULL || adapter->ops == NULL ||
        adapter->state != COMPANION_S3_AUDIO_TARGET_ACTIVE) {
        return false;
    }
    tx_ok = adapter->ops->disable_tx(adapter->context, adapter->tx_channel);
    rx_ok = adapter->ops->disable_rx(adapter->context, adapter->rx_channel);
    if (!tx_ok || !rx_ok) {
        adapter->state = COMPANION_S3_AUDIO_TARGET_FAULT;
        return false;
    }
    adapter->state = COMPANION_S3_AUDIO_TARGET_READY;
    return true;
}

bool companion_s3_audio_target_deinit(companion_s3_audio_target_adapter_t *adapter) {
    bool rx_ok;
    bool tx_ok;
    if (adapter == NULL || adapter->ops == NULL ||
        adapter->state == COMPANION_S3_AUDIO_TARGET_UNBOUND ||
        adapter->state == COMPANION_S3_AUDIO_TARGET_FAULT || adapter->rx_channel == NULL ||
        adapter->tx_channel == NULL) {
        return false;
    }
    if (adapter->state != COMPANION_S3_AUDIO_TARGET_READY) {
        return false;
    }
    rx_ok = adapter->ops->delete_channel(adapter->context, adapter->rx_channel);
    tx_ok = adapter->ops->delete_channel(adapter->context, adapter->tx_channel);
    if (!rx_ok || !tx_ok) {
        adapter->state = COMPANION_S3_AUDIO_TARGET_FAULT;
        return false;
    }
    clear_channels(adapter);
    adapter->state = COMPANION_S3_AUDIO_TARGET_BOUND;
    return true;
}
