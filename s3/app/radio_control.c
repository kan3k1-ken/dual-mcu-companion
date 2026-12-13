#include "radio_control.h"

#include <stddef.h>
#include <string.h>

bool companion_s3_radio_kind_parse(const char *name, companion_s3_radio_kind_t *kind) {
    if (name == NULL || kind == NULL) {
        return false;
    }
    if (strcmp(name, "wifi") == 0) {
        *kind = COMPANION_S3_RADIO_WIFI;
        return true;
    }
    if (strcmp(name, "bluetooth") == 0) {
        *kind = COMPANION_S3_RADIO_BLUETOOTH;
        return true;
    }
    return false;
}

const char *companion_s3_radio_kind_name(companion_s3_radio_kind_t kind) {
    return kind == COMPANION_S3_RADIO_WIFI ? "wifi" : "bluetooth";
}

const char *companion_s3_radio_status_name(companion_s3_radio_status_t status) {
    switch (status) {
    case COMPANION_S3_RADIO_STATUS_OFF:
        return "OFF";
    case COMPANION_S3_RADIO_STATUS_ONLINE:
        return "ONLINE";
    case COMPANION_S3_RADIO_STATUS_DEGRADED:
        return "DEGRADED";
    case COMPANION_S3_RADIO_STATUS_SOFTAP_RECOVERY:
        return "SOFTAP_RECOVERY";
    case COMPANION_S3_RADIO_STATUS_ADVERTISING:
        return "ADVERTISING";
    case COMPANION_S3_RADIO_STATUS_CONNECTED:
        return "CONNECTED";
    case COMPANION_S3_RADIO_STATUS_UNAVAILABLE:
    default:
        return "UNAVAILABLE";
    }
}

bool companion_s3_radio_control_observe(const companion_s3_radio_control_ops_t *ops,
                                        companion_s3_radio_snapshot_t *snapshot) {
    if (ops == NULL || ops->observe == NULL || snapshot == NULL) {
        return false;
    }
    *snapshot = (companion_s3_radio_snapshot_t){
        .wifi_status = COMPANION_S3_RADIO_STATUS_UNAVAILABLE,
        .bluetooth_status = COMPANION_S3_RADIO_STATUS_UNAVAILABLE,
        .bluetooth_reason = "RADIO_UNAVAILABLE",
    };
    if (!ops->observe(ops->context, snapshot)) {
        return false;
    }
    if (snapshot->bluetooth_reason == NULL) {
        snapshot->bluetooth_reason = "OK";
    }
    return true;
}

const char *companion_s3_radio_control_set(const companion_s3_radio_control_ops_t *ops,
                                           companion_s3_radio_kind_t kind, bool enabled,
                                           bool via_wifi_lan,
                                           companion_s3_radio_snapshot_t *after) {
    companion_s3_radio_snapshot_t before;
    const char *reason;

    if (after != NULL) {
        *after = (companion_s3_radio_snapshot_t){
            .wifi_status = COMPANION_S3_RADIO_STATUS_UNAVAILABLE,
            .bluetooth_status = COMPANION_S3_RADIO_STATUS_UNAVAILABLE,
            .bluetooth_reason = "RADIO_UNAVAILABLE",
        };
    }
    if (ops == NULL || ops->observe == NULL) {
        return "RADIO_UNAVAILABLE";
    }
    if (!companion_s3_radio_control_observe(ops, &before)) {
        return "RADIO_UNAVAILABLE";
    }
    if (after != NULL) {
        *after = before;
    }
    if (kind == COMPANION_S3_RADIO_WIFI) {
        if (!enabled && via_wifi_lan && !before.bluetooth_enabled) {
            return "WIFI_ACTIVE_CONTROL_LINK";
        }
        if (ops->set_wifi == NULL) {
            return "RADIO_UNAVAILABLE";
        }
        reason = ops->set_wifi(ops->context, enabled);
    } else if (kind == COMPANION_S3_RADIO_BLUETOOTH) {
        if (ops->set_bluetooth == NULL) {
            return "RADIO_UNAVAILABLE";
        }
        reason = ops->set_bluetooth(ops->context, enabled);
    } else {
        return "INVALID_REQUEST";
    }
    if (reason == NULL) {
        reason = "RADIO_UNAVAILABLE";
    }
    if (after != NULL) {
        (void)companion_s3_radio_control_observe(ops, after);
    }
    return reason;
}
