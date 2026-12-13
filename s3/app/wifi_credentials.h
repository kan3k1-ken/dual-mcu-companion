#ifndef COMPANION_S3_WIFI_CREDENTIALS_H
#define COMPANION_S3_WIFI_CREDENTIALS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_S3_WIFI_SSID_MAX_BYTES (32U)
#define COMPANION_S3_WIFI_PASSWORD_MAX_BYTES (63U)
#define COMPANION_S3_WIFI_MAX_RETRIES (8U)
#define COMPANION_S3_WIFI_RECOVERY_RETRY_INTERVAL_MS (60000U)

typedef struct {
    const char *ssid;
    const char *password;
} companion_s3_wifi_credentials_input_t;

typedef struct {
    char ssid[COMPANION_S3_WIFI_SSID_MAX_BYTES + 1U];
    char password[COMPANION_S3_WIFI_PASSWORD_MAX_BYTES + 1U];
    bool configured;
} companion_s3_wifi_credentials_t;

typedef enum {
    COMPANION_S3_WIFI_LINK_UNKNOWN = 0,
    COMPANION_S3_WIFI_LINK_DEGRADED,
    COMPANION_S3_WIFI_LINK_CONNECTING,
    COMPANION_S3_WIFI_LINK_ONLINE
} companion_s3_wifi_link_state_kind_t;

typedef struct {
    companion_s3_wifi_link_state_kind_t state;
    uint8_t retry_count;
} companion_s3_wifi_link_state_t;

void companion_s3_wifi_credentials_init(companion_s3_wifi_credentials_t *credentials);
bool companion_s3_wifi_credentials_set(companion_s3_wifi_credentials_t *credentials,
                                       const companion_s3_wifi_credentials_input_t *input);
void companion_s3_wifi_credentials_clear(companion_s3_wifi_credentials_t *credentials);
bool companion_s3_wifi_credentials_is_configured(
    const companion_s3_wifi_credentials_t *credentials);

void companion_s3_wifi_link_state_init(companion_s3_wifi_link_state_t *link);
bool companion_s3_wifi_link_mark_connecting(companion_s3_wifi_link_state_t *link);
bool companion_s3_wifi_link_mark_online(companion_s3_wifi_link_state_t *link);
bool companion_s3_wifi_link_mark_disconnected(companion_s3_wifi_link_state_t *link);
bool companion_s3_wifi_link_retries_exhausted(const companion_s3_wifi_link_state_t *link);
bool companion_s3_wifi_recovery_retry_due(bool credentials_loaded, bool bootstrap_active,
                                         bool bootstrap_client_associated, uint32_t now_ms,
                                         uint32_t bootstrap_started_ms);

#endif
