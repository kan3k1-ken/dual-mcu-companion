#include "network_target_adapter.h"

#include <stddef.h>
#include <string.h>
#include <stdint.h>

#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "esp_random.h"
#include "nvs.h"

#define COMPANION_S3_WIFI_BOOTSTRAP_SSID "Companion-Setup"
/* Stable first-boot credential keeps provisioning reproducible across a
 * debugger reset.  The AP is disabled as soon as authenticated Wi-Fi
 * credentials are accepted, so this is not a persistent product network. */
#define COMPANION_S3_WIFI_BOOTSTRAP_PASSPHRASE "CompanionS3-26A7"

#define COMPANION_S3_NETWORK_LOG_TAG "companion_softap"

/* The encrypted provisioning owner is authoritative for Wi-Fi credentials.
 * This driver cache was populated by older firmware and is never a product
 * configuration namespace. Reclaim it before the radio/SDK owns a handle;
 * nvs_enable stays zero so the duplicate cache cannot grow back. */
static bool reclaim_wifi_driver_cache(void) {
    nvs_stats_t before = {0}, after = {0};
    nvs_handle_t handle;
    size_t entries = 0U;
    if (nvs_get_stats(NULL, &before) != ESP_OK)
        return false;
    esp_err_t result = nvs_open("nvs.net80211", NVS_READONLY, &handle);
    if (result == ESP_ERR_NVS_NOT_FOUND) {
        ESP_LOGI(COMPANION_S3_NETWORK_LOG_TAG, "Wi-Fi driver cache absent NVS used=%u free=%u",
                 (unsigned)before.used_entries, (unsigned)before.free_entries);
        return true;
    }
    if (result != ESP_OK)
        return false;
    result = nvs_get_used_entry_count(handle, &entries);
    nvs_close(handle);
    if (result != ESP_OK)
        return false;
    if (entries == 0U)
        return true; /* Never open a writer for an empty cache. */
    result = nvs_open("nvs.net80211", NVS_READWRITE, &handle);
    if (result != ESP_OK)
        return false;
    result = nvs_erase_all(handle);
    if (result == ESP_OK)
        result = nvs_commit(handle);
    nvs_close(handle);
    if (result != ESP_OK || nvs_get_stats(NULL, &after) != ESP_OK)
        return false;
    ESP_LOGI(COMPANION_S3_NETWORK_LOG_TAG,
             "Wi-Fi obsolete driver cache reclaimed entries=%u NVS used=%u->%u free=%u->%u",
             (unsigned)entries, (unsigned)before.used_entries, (unsigned)after.used_entries,
             (unsigned)before.free_entries, (unsigned)after.free_entries);
    return true;
}

static bool start_bootstrap(companion_s3_network_target_adapter_t *adapter);

static void project_connectivity(companion_s3_network_state_t *state,
                                 companion_s3_connectivity_t connectivity) {
    if (state != NULL) {
        (void)companion_s3_network_state_set(state, connectivity);
    }
}

static void report_bootstrap_dhcp(const companion_s3_network_target_adapter_t *adapter) {
    esp_netif_dhcp_status_t dhcp_status = ESP_NETIF_DHCP_INIT;
    esp_netif_ip_info_t ip_info = {0};
    uint32_t lease_seconds = 0U;
    esp_err_t dhcp_result;
    esp_err_t ip_result;
    esp_err_t lease_result;
    esp_netif_t *access_point_netif;

    if (adapter == NULL || !adapter->bootstrap_active || adapter->access_point_netif == NULL) {
        return;
    }
    access_point_netif = (esp_netif_t *)adapter->access_point_netif;
    dhcp_result = esp_netif_dhcps_get_status(access_point_netif, &dhcp_status);
    ip_result = esp_netif_get_ip_info(access_point_netif, &ip_info);
    lease_result = esp_netif_dhcps_option(access_point_netif, ESP_NETIF_OP_GET,
                                          ESP_NETIF_IP_ADDRESS_LEASE_TIME, &lease_seconds,
                                          sizeof(lease_seconds));
    ESP_LOGI(COMPANION_S3_NETWORK_LOG_TAG,
             "SoftAP DHCP runtime status=%d result=%s ip_result=%s ip=" IPSTR
             " lease_result=%s lease_seconds=%lu",
             (int)dhcp_status, esp_err_to_name(dhcp_result), esp_err_to_name(ip_result),
             IP2STR(&ip_info.ip), esp_err_to_name(lease_result), (unsigned long)lease_seconds);
}

static void network_event(void *context, esp_event_base_t event_base, int32_t event_id,
                          void *event_data) {
    companion_s3_network_target_adapter_t *adapter = context;

    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_CONNECTED) {
        const wifi_event_sta_connected_t *connected = event_data;

        ESP_LOGI(COMPANION_S3_NETWORK_LOG_TAG, "Wi-Fi STA associated channel=%u authmode=%u",
                 connected == NULL ? 0U : (unsigned)connected->channel,
                 connected == NULL ? 0U : (unsigned)connected->authmode);
    } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        (void)companion_s3_wifi_link_mark_online(&adapter->link);
        adapter->bootstrap_started_ms = 0U;
        project_connectivity(adapter->state, COMPANION_S3_CONNECTIVITY_ONLINE);
    } else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START) {
        if (adapter->credentials_loaded && !adapter->bootstrap_active &&
            adapter->link.state != COMPANION_S3_WIFI_LINK_CONNECTING) {
            (void)companion_s3_wifi_link_mark_connecting(&adapter->link);
            project_connectivity(adapter->state, COMPANION_S3_CONNECTIVITY_DEGRADED);
            (void)esp_wifi_connect();
        }
    } else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED) {
        const wifi_event_sta_disconnected_t *disconnected = event_data;

        (void)companion_s3_wifi_link_mark_disconnected(&adapter->link);
        ESP_LOGW(COMPANION_S3_NETWORK_LOG_TAG,
                 "Wi-Fi STA disconnected reason=%u rssi=%d retry=%u/%u",
                 disconnected == NULL ? 0U : (unsigned)disconnected->reason,
                 disconnected == NULL ? 0 : (int)disconnected->rssi,
                 (unsigned)adapter->link.retry_count, (unsigned)COMPANION_S3_WIFI_MAX_RETRIES);
        project_connectivity(adapter->state, COMPANION_S3_CONNECTIVITY_DEGRADED);
        if (adapter->credentials_loaded && !adapter->bootstrap_active) {
            if (!companion_s3_wifi_link_retries_exhausted(&adapter->link)) {
                (void)esp_wifi_connect();
            } else if (start_bootstrap(adapter)) {
                ESP_LOGW(COMPANION_S3_NETWORK_LOG_TAG,
                         "Wi-Fi retries exhausted; recovery AP SSID=%s passphrase=%s "
                         "(serial-only)",
                         COMPANION_S3_WIFI_BOOTSTRAP_SSID, adapter->bootstrap_passphrase);
            } else {
                ESP_LOGE(COMPANION_S3_NETWORK_LOG_TAG,
                         "Wi-Fi retries exhausted; recovery AP start failed");
            }
        }
    } else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_AP_STACONNECTED) {
        const wifi_event_ap_staconnected_t *connected = event_data;

        adapter->bootstrap_client_associated = true;
        ESP_LOGI(COMPANION_S3_NETWORK_LOG_TAG, "SoftAP client associated aid=%u",
                 connected == NULL ? 0U : connected->aid);
        report_bootstrap_dhcp(adapter);
    } else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_AP_STADISCONNECTED) {
        const wifi_event_ap_stadisconnected_t *disconnected = event_data;

        adapter->bootstrap_client_associated = false;
        ESP_LOGW(COMPANION_S3_NETWORK_LOG_TAG, "SoftAP client disconnected reason=%u",
                 disconnected == NULL ? 0U : disconnected->reason);
    } else if (event_base == IP_EVENT && event_id == IP_EVENT_AP_STAIPASSIGNED) {
        const ip_event_ap_staipassigned_t *assigned = event_data;
        esp_ip4_addr_t assigned_ip = {0};

        if (assigned != NULL) {
            assigned_ip = assigned->ip;
        }
        ESP_LOGI(COMPANION_S3_NETWORK_LOG_TAG, "SoftAP DHCP assigned client_ip=" IPSTR,
                 IP2STR(&assigned_ip));
    }
}

static bool acceptable_init_result(esp_err_t result) {
    return result == ESP_OK || result == ESP_ERR_INVALID_STATE;
}

static void wipe_station_config(wifi_config_t *config) {
    volatile uint8_t *bytes = (volatile uint8_t *)config;

    if (bytes != NULL) {
        for (size_t index = 0U; index < sizeof(*config); ++index) {
            bytes[index] = 0U;
        }
    }
}

static void stop_bootstrap(companion_s3_network_target_adapter_t *adapter) {
    wifi_config_t empty = {0};
    if (adapter == NULL || !adapter->bootstrap_active) {
        return;
    }
    ESP_LOGI(COMPANION_S3_NETWORK_LOG_TAG,
             "SoftAP bootstrap stopping reason=authenticated-credentials");
    (void)esp_wifi_set_config(WIFI_IF_AP, &empty);
    (void)esp_wifi_set_mode(WIFI_MODE_STA);
    adapter->bootstrap_active = false;
    adapter->bootstrap_consumed = false;
    adapter->bootstrap_session_id = 0U;
    adapter->bootstrap_started_ms = 0U;
    memset(adapter->bootstrap_passphrase, 0, sizeof(adapter->bootstrap_passphrase));
    wipe_station_config(&empty);
}

static bool suspend_bootstrap_for_retry(companion_s3_network_target_adapter_t *adapter) {
    if (adapter == NULL || !adapter->bootstrap_active ||
        esp_wifi_set_mode(WIFI_MODE_STA) != ESP_OK) {
        return false;
    }
    adapter->bootstrap_active = false;
    adapter->bootstrap_consumed = false;
    adapter->bootstrap_session_id = 0U;
    adapter->bootstrap_started_ms = 0U;
    memset(adapter->bootstrap_passphrase, 0, sizeof(adapter->bootstrap_passphrase));
    return true;
}

static bool start_bootstrap(companion_s3_network_target_adapter_t *adapter) {
    wifi_config_t ap_config = {0};
    if (adapter == NULL || adapter->access_point_netif == NULL || adapter->bootstrap_active) {
        return false;
    }
    (void)memcpy(adapter->bootstrap_passphrase, COMPANION_S3_WIFI_BOOTSTRAP_PASSPHRASE,
                 sizeof(adapter->bootstrap_passphrase));
    adapter->bootstrap_passphrase[COMPANION_S3_WIFI_BOOTSTRAP_PASSPHRASE_BYTES] = '\0';
    (void)memcpy(ap_config.ap.ssid, COMPANION_S3_WIFI_BOOTSTRAP_SSID,
                 sizeof(COMPANION_S3_WIFI_BOOTSTRAP_SSID));
    (void)memcpy(ap_config.ap.password, adapter->bootstrap_passphrase,
                 sizeof(adapter->bootstrap_passphrase));
    ap_config.ap.ssid_len = (uint8_t)(sizeof(COMPANION_S3_WIFI_BOOTSTRAP_SSID) - 1U);
    ap_config.ap.authmode = WIFI_AUTH_WPA2_PSK;
    /* Match the known-good provisioning profile: one authenticated setup
     * client at a time, avoiding stale association state during pairing. */
    ap_config.ap.max_connection = 1U;
    ap_config.ap.ssid_hidden = 0U;
    /* Keep first-time provisioning on a dedicated AP radio profile.  APSTA
     * can resurrect a stale station profile from Wi-Fi NVS and contend for
     * the radio during the WPA handshake.  apply_station_config() switches
     * to STA only after authenticated credentials arrive. */
    ap_config.ap.pmf_cfg.required = false;
    if (esp_wifi_set_mode(WIFI_MODE_AP) != ESP_OK ||
        esp_wifi_set_config(WIFI_IF_AP, &ap_config) != ESP_OK) {
        wipe_station_config(&ap_config);
        memset(adapter->bootstrap_passphrase, 0, sizeof(adapter->bootstrap_passphrase));
        return false;
    }
    wipe_station_config(&ap_config);
    adapter->bootstrap_active = true;
    return true;
}

static void report_bootstrap_runtime_config(const companion_s3_network_target_adapter_t *adapter) {
    wifi_config_t applied = {0};
    const bool readable = adapter != NULL && adapter->bootstrap_active &&
                          esp_wifi_get_config(WIFI_IF_AP, &applied) == ESP_OK;
    bool password_match = false;

    if (!readable) {
        ESP_LOGW(COMPANION_S3_NETWORK_LOG_TAG, "SoftAP runtime config unreadable");
        wipe_station_config(&applied);
        return;
    }
    password_match = memcmp(applied.ap.password, adapter->bootstrap_passphrase,
                            sizeof(adapter->bootstrap_passphrase)) == 0;
    ESP_LOGI(COMPANION_S3_NETWORK_LOG_TAG,
             "SoftAP runtime config password_match=%u authmode=%u pmf_required=%u channel=%u "
             "max_clients=%u",
             password_match ? 1U : 0U, (unsigned)applied.ap.authmode,
             applied.ap.pmf_cfg.required ? 1U : 0U, (unsigned)applied.ap.channel,
             (unsigned)applied.ap.max_connection);
    wipe_station_config(&applied);
}

static bool apply_station_config(companion_s3_network_target_adapter_t *adapter,
                                 const companion_s3_wifi_credentials_t *credentials) {
    wifi_config_t station_config = {0};
    esp_err_t connect_status;

    if (adapter == NULL || !adapter->initialized ||
        !companion_s3_wifi_credentials_is_configured(credentials)) {
        return false;
    }
    ESP_LOGI(COMPANION_S3_NETWORK_LOG_TAG,
             "switching SoftAP to STA reason=authenticated-credentials");
    if (adapter->station_netif == NULL) {
        adapter->station_netif = esp_netif_create_default_wifi_sta();
        if (adapter->station_netif == NULL) {
            ESP_LOGE(COMPANION_S3_NETWORK_LOG_TAG, "failed to create deferred STA netif");
            return false;
        }
    }
    stop_bootstrap(adapter);
    (void)memcpy(station_config.sta.ssid, credentials->ssid, sizeof(station_config.sta.ssid));
    (void)memcpy(station_config.sta.password, credentials->password,
                 sizeof(station_config.sta.password));
    if (esp_wifi_set_config(WIFI_IF_STA, &station_config) != ESP_OK) {
        wipe_station_config(&station_config);
        return false;
    }
    wipe_station_config(&station_config);
    adapter->credentials_loaded = true;
    companion_s3_wifi_link_state_init(&adapter->link);
    (void)companion_s3_wifi_link_mark_connecting(&adapter->link);
    project_connectivity(adapter->state, COMPANION_S3_CONNECTIVITY_DEGRADED);
    (void)esp_wifi_disconnect();
    connect_status = esp_wifi_connect();
    return connect_status == ESP_OK || connect_status == ESP_ERR_INVALID_STATE;
}

bool companion_s3_network_target_adapter_init(companion_s3_network_target_adapter_t *adapter,
                                              companion_s3_network_state_t *state,
                                              const companion_s3_wifi_credentials_t *credentials) {
    wifi_init_config_t wifi_config = WIFI_INIT_CONFIG_DEFAULT();
    wifi_config_t station_config = {0};
    esp_netif_t *station_netif;
    esp_netif_t *access_point_netif;

    if (adapter == NULL || state == NULL) {
        return false;
    }
    *adapter = (companion_s3_network_target_adapter_t){0};
    companion_s3_wifi_link_state_init(&adapter->link);
    if (credentials != NULL && companion_s3_wifi_credentials_is_configured(credentials)) {
        adapter->credentials = *credentials;
        adapter->credentials_loaded = true;
    }
    /* Disable the duplicate driver store at initialization, before any SDK
     * defaults can consume the shared protected NVS. */
    wifi_config.nvs_enable = 0;
    if (!reclaim_wifi_driver_cache())
        return false;
    if (!acceptable_init_result(esp_netif_init()) ||
        !acceptable_init_result(esp_event_loop_create_default())) {
        return false;
    }
    station_netif = NULL;
    access_point_netif = NULL;
    if (adapter->credentials_loaded) {
        station_netif = esp_netif_create_default_wifi_sta();
    }
    access_point_netif = esp_netif_create_default_wifi_ap();
    if ((adapter->credentials_loaded && station_netif == NULL) || access_point_netif == NULL ||
        esp_wifi_init(&wifi_config) != ESP_OK ||
        /* The provisioning owner persists credentials in encrypted NVS.
         * Keep SDK run configuration in RAM instead of duplicating those
         * writes into the shared protected store. */
        esp_wifi_set_storage(WIFI_STORAGE_RAM) != ESP_OK) {
        return false;
    }
    if (adapter->credentials_loaded) {
        if (esp_wifi_set_mode(WIFI_MODE_STA) != ESP_OK) {
            return false;
        }
        (void)memcpy(station_config.sta.ssid, adapter->credentials.ssid,
                     sizeof(station_config.sta.ssid));
        (void)memcpy(station_config.sta.password, adapter->credentials.password,
                     sizeof(station_config.sta.password));
        if (esp_wifi_set_config(WIFI_IF_STA, &station_config) != ESP_OK) {
            wipe_station_config(&station_config);
            companion_s3_wifi_credentials_clear(&adapter->credentials);
            adapter->credentials_loaded = false;
            return false;
        }
        wipe_station_config(&station_config);
        companion_s3_wifi_credentials_clear(&adapter->credentials);
    }
    adapter->state = state;
    adapter->station_netif = station_netif;
    adapter->access_point_netif = access_point_netif;
    adapter->initialized = true;
    ESP_LOGI(COMPANION_S3_NETWORK_LOG_TAG, "Wi-Fi startup branch=%s",
             adapter->credentials_loaded ? "sta-configured" : "ap-only-bootstrap");
    /* ESP-IDF's APSTA example configures radio mode and AP parameters before
     * starting Wi-Fi. Starting first leaves this bootstrap AP dependent on a
     * live reconfiguration path that rejected physical client associations. */
    if (!adapter->credentials_loaded && !start_bootstrap(adapter)) {
        adapter->initialized = false;
        return false;
    }
    if (esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, network_event, adapter,
                                            NULL) != ESP_OK ||
        esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP, network_event, adapter,
                                            NULL) != ESP_OK ||
        esp_event_handler_instance_register(IP_EVENT, IP_EVENT_AP_STAIPASSIGNED, network_event,
                                            adapter, NULL) != ESP_OK ||
        esp_wifi_start() != ESP_OK) {
        adapter->initialized = false;
        return false;
    }
    if (adapter->bootstrap_active) {
        esp_netif_dhcp_status_t dhcp_status = ESP_NETIF_DHCP_INIT;

        if (esp_netif_dhcps_get_status(access_point_netif, &dhcp_status) == ESP_OK &&
            dhcp_status != ESP_NETIF_DHCP_STARTED) {
            const esp_err_t dhcp_start_result = esp_netif_dhcps_start(access_point_netif);

            ESP_LOGW(COMPANION_S3_NETWORK_LOG_TAG,
                     "SoftAP DHCP was not started after Wi-Fi start; restart result=%s",
                     esp_err_to_name(dhcp_start_result));
        }
        report_bootstrap_runtime_config(adapter);
        report_bootstrap_dhcp(adapter);
    }
    project_connectivity(state, COMPANION_S3_CONNECTIVITY_DEGRADED);
    return true;
}

bool companion_s3_network_target_adapter_apply_credentials(
    companion_s3_network_target_adapter_t *adapter,
    const companion_s3_wifi_credentials_t *credentials) {
    return apply_station_config(adapter, credentials);
}

bool companion_s3_network_target_adapter_clear_credentials(
    companion_s3_network_target_adapter_t *adapter) {
    wifi_config_t station_config = {0};

    if (adapter == NULL || !adapter->initialized) {
        return false;
    }
    if (esp_wifi_set_config(WIFI_IF_STA, &station_config) != ESP_OK) {
        wipe_station_config(&station_config);
        return false;
    }
    wipe_station_config(&station_config);
    adapter->credentials_loaded = false;
    companion_s3_wifi_credentials_clear(&adapter->credentials);
    (void)esp_wifi_disconnect();
    project_connectivity(adapter->state, COMPANION_S3_CONNECTIVITY_DEGRADED);
    return true;
}

bool companion_s3_network_target_adapter_step(companion_s3_network_target_adapter_t *adapter,
                                              uint32_t now_ms) {
    if (adapter == NULL || !adapter->initialized || now_ms == 0U) {
        return false;
    }
    if (adapter->bootstrap_active && adapter->bootstrap_started_ms == 0U) {
        adapter->bootstrap_started_ms = now_ms;
    }
    if (companion_s3_wifi_recovery_retry_due(adapter->credentials_loaded, adapter->bootstrap_active,
                                             adapter->bootstrap_client_associated, now_ms,
                                             adapter->bootstrap_started_ms)) {
        esp_err_t connect_status;

        ESP_LOGW(COMPANION_S3_NETWORK_LOG_TAG, "recovery AP idle; retrying saved STA credentials");
        adapter->bootstrap_started_ms = now_ms;
        companion_s3_wifi_link_state_init(&adapter->link);
        (void)companion_s3_wifi_link_mark_connecting(&adapter->link);
        project_connectivity(adapter->state, COMPANION_S3_CONNECTIVITY_DEGRADED);
        if (!suspend_bootstrap_for_retry(adapter)) {
            ESP_LOGW(COMPANION_S3_NETWORK_LOG_TAG,
                     "STA recovery retry mode switch failed; retaining setup AP");
            return true;
        }
        connect_status = esp_wifi_connect();
        if (!acceptable_init_result(connect_status)) {
            ESP_LOGW(COMPANION_S3_NETWORK_LOG_TAG,
                     "STA recovery retry could not start result=%s; restoring setup AP",
                     esp_err_to_name(connect_status));
            if (!start_bootstrap(adapter)) {
                ESP_LOGE(COMPANION_S3_NETWORK_LOG_TAG,
                         "STA recovery retry and setup AP restore both failed");
            }
        }
    }
#if COMPANION_S3_WIFI_BOOTSTRAP_TIMEOUT_MS != 0U
    if (adapter->bootstrap_active && (uint32_t)(now_ms - adapter->bootstrap_started_ms) >=
                                         COMPANION_S3_WIFI_BOOTSTRAP_TIMEOUT_MS) {
        stop_bootstrap(adapter);
    }
#endif
    return true;
}

bool companion_s3_network_target_adapter_bootstrap_active(
    const companion_s3_network_target_adapter_t *adapter) {
    return adapter != NULL && adapter->bootstrap_active;
}

bool companion_s3_network_target_adapter_client_associated(
    const companion_s3_network_target_adapter_t *adapter) {
    return adapter != NULL && adapter->bootstrap_client_associated;
}

bool companion_s3_network_target_adapter_authorize_bootstrap(
    companion_s3_network_target_adapter_t *adapter, const char *passphrase,
    size_t passphrase_length, uint32_t now_ms, uint32_t *session_id) {
    uint32_t candidate;

    if (session_id != NULL) {
        *session_id = 0U;
    }
    if (adapter == NULL || passphrase == NULL || session_id == NULL || now_ms == 0U ||
        !adapter->bootstrap_active || adapter->bootstrap_started_ms == 0U ||
#if COMPANION_S3_WIFI_BOOTSTRAP_TIMEOUT_MS != 0U
        (uint32_t)(now_ms - adapter->bootstrap_started_ms) >=
            COMPANION_S3_WIFI_BOOTSTRAP_TIMEOUT_MS ||
#endif
        passphrase_length != COMPANION_S3_WIFI_BOOTSTRAP_PASSPHRASE_BYTES ||
        memcmp(passphrase, adapter->bootstrap_passphrase, passphrase_length) != 0) {
        return false;
    }
    if (adapter->bootstrap_consumed) {
        *session_id = adapter->bootstrap_session_id;
        return *session_id != 0U;
    }
    candidate = esp_random();
    if (candidate == 0U) {
        candidate = 1U;
    }
    adapter->bootstrap_session_id = candidate;
    *session_id = candidate;
    adapter->bootstrap_consumed = true;
    return true;
}

const char *companion_s3_network_target_adapter_bootstrap_passphrase(
    const companion_s3_network_target_adapter_t *adapter) {
    return adapter == NULL || !adapter->bootstrap_active ? NULL : adapter->bootstrap_passphrase;
}
