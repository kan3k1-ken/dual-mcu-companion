#include "wifi_credentials.h"

#include <string.h>

static bool bounded_string(const char *value, size_t maximum, size_t *length) {
    if (value == NULL || length == NULL) {
        return false;
    }
    for (size_t measured = 0U; measured <= maximum; ++measured) {
        if (value[measured] == '\0') {
            if (measured == 0U) {
                return false;
            }
            *length = measured;
            return true;
        }
    }
    return false;
}

void companion_s3_wifi_credentials_init(companion_s3_wifi_credentials_t *credentials) {
    if (credentials != NULL) {
        *credentials = (companion_s3_wifi_credentials_t){0};
    }
}

bool companion_s3_wifi_credentials_set(companion_s3_wifi_credentials_t *credentials,
                                       const companion_s3_wifi_credentials_input_t *input) {
    size_t ssid_length;
    size_t password_length;

    if (credentials == NULL || input == NULL ||
        !bounded_string(input->ssid, COMPANION_S3_WIFI_SSID_MAX_BYTES, &ssid_length) ||
        !bounded_string(input->password, COMPANION_S3_WIFI_PASSWORD_MAX_BYTES, &password_length)) {
        return false;
    }
    memset(credentials, 0, sizeof(*credentials));
    memcpy(credentials->ssid, input->ssid, ssid_length);
    memcpy(credentials->password, input->password, password_length);
    credentials->configured = true;
    return true;
}

void companion_s3_wifi_credentials_clear(companion_s3_wifi_credentials_t *credentials) {
    if (credentials != NULL) {
        volatile char *ssid = credentials->ssid;
        volatile char *password = credentials->password;
        for (size_t index = 0U; index < sizeof(credentials->ssid); ++index) {
            ssid[index] = 0;
        }
        for (size_t index = 0U; index < sizeof(credentials->password); ++index) {
            password[index] = 0;
        }
        credentials->configured = false;
    }
}

bool companion_s3_wifi_credentials_is_configured(
    const companion_s3_wifi_credentials_t *credentials) {
    return credentials != NULL && credentials->configured && credentials->ssid[0] != '\0' &&
           credentials->password[0] != '\0';
}

void companion_s3_wifi_link_state_init(companion_s3_wifi_link_state_t *link) {
    if (link != NULL) {
        *link = (companion_s3_wifi_link_state_t){
            .state = COMPANION_S3_WIFI_LINK_UNKNOWN,
            .retry_count = 0U,
        };
    }
}

bool companion_s3_wifi_link_mark_connecting(companion_s3_wifi_link_state_t *link) {
    if (link == NULL) {
        return false;
    }
    link->state = COMPANION_S3_WIFI_LINK_CONNECTING;
    return true;
}

bool companion_s3_wifi_link_mark_online(companion_s3_wifi_link_state_t *link) {
    if (link == NULL) {
        return false;
    }
    link->state = COMPANION_S3_WIFI_LINK_ONLINE;
    link->retry_count = 0U;
    return true;
}

bool companion_s3_wifi_link_mark_disconnected(companion_s3_wifi_link_state_t *link) {
    if (link == NULL) {
        return false;
    }
    link->state = COMPANION_S3_WIFI_LINK_DEGRADED;
    if (link->retry_count < COMPANION_S3_WIFI_MAX_RETRIES) {
        link->retry_count++;
    }
    return true;
}

bool companion_s3_wifi_link_retries_exhausted(const companion_s3_wifi_link_state_t *link) {
    return link != NULL && link->retry_count >= COMPANION_S3_WIFI_MAX_RETRIES;
}

bool companion_s3_wifi_recovery_retry_due(bool credentials_loaded, bool bootstrap_active,
                                          bool bootstrap_client_associated, uint32_t now_ms,
                                          uint32_t bootstrap_started_ms) {
    if (!credentials_loaded || !bootstrap_active || bootstrap_client_associated || now_ms == 0U ||
        bootstrap_started_ms == 0U) {
        return false;
    }
    return (uint32_t)(now_ms - bootstrap_started_ms) >=
           COMPANION_S3_WIFI_RECOVERY_RETRY_INTERVAL_MS;
}
