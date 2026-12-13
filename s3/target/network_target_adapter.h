#ifndef COMPANION_S3_NETWORK_TARGET_ADAPTER_H
#define COMPANION_S3_NETWORK_TARGET_ADAPTER_H

#include <stdbool.h>

#include "network_state.h"
#include "wifi_credentials.h"

/* The bootstrap AP remains available until authenticated credentials are
 * submitted.  A wall-clock expiry made the setup network disappear while an
 * operator was still connecting/configuring the device. */
#define COMPANION_S3_WIFI_BOOTSTRAP_TIMEOUT_MS (0U)
#define COMPANION_S3_WIFI_BOOTSTRAP_PASSPHRASE_BYTES (16U)

typedef struct {
    companion_s3_network_state_t *state;
    void *station_netif;
    void *access_point_netif;
    companion_s3_wifi_credentials_t credentials;
    companion_s3_wifi_link_state_t link;
    bool initialized;
    bool credentials_loaded;
    bool bootstrap_active;
    bool bootstrap_client_associated;
    bool bootstrap_consumed;
    uint32_t bootstrap_session_id;
    uint32_t bootstrap_started_ms;
    char bootstrap_passphrase[COMPANION_S3_WIFI_BOOTSTRAP_PASSPHRASE_BYTES + 1U];
} companion_s3_network_target_adapter_t;

/* Initializes the ESP-IDF station/event boundary and projects connection
 * events to the hardware-free network state. Wi-Fi credentials and any
 * connect request remain owned by authenticated provisioning, not this
 * observer. Call once at boot from task context. */
bool companion_s3_network_target_adapter_init(companion_s3_network_target_adapter_t *adapter,
                                              companion_s3_network_state_t *state,
                                              const companion_s3_wifi_credentials_t *credentials);

/* Applies a validated replacement from the main-loop provisioning owner. No
 * caller-owned secret is retained after the ESP-IDF station configuration is
 * copied. The adapter reconnects with the bounded existing retry policy. */
bool companion_s3_network_target_adapter_apply_credentials(
    companion_s3_network_target_adapter_t *adapter,
    const companion_s3_wifi_credentials_t *credentials);

/* Clears station credentials and disconnects without exposing the secret. */
bool companion_s3_network_target_adapter_clear_credentials(
    companion_s3_network_target_adapter_t *adapter);

/* Advances the bounded first-time SoftAP bootstrap from the main task. */
bool companion_s3_network_target_adapter_step(companion_s3_network_target_adapter_t *adapter,
                                              uint32_t now_ms);

bool companion_s3_network_target_adapter_bootstrap_active(
    const companion_s3_network_target_adapter_t *adapter);
bool companion_s3_network_target_adapter_client_associated(
    const companion_s3_network_target_adapter_t *adapter);
const char *companion_s3_network_target_adapter_bootstrap_passphrase(
    const companion_s3_network_target_adapter_t *adapter);

/* Exchanges the serial-only bootstrap secret for one target-owned session id. */
bool companion_s3_network_target_adapter_authorize_bootstrap(
    companion_s3_network_target_adapter_t *adapter, const char *passphrase,
    size_t passphrase_length, uint32_t now_ms, uint32_t *session_id);

#endif
