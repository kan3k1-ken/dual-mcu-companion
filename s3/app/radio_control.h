#ifndef COMPANION_S3_RADIO_CONTROL_H
#define COMPANION_S3_RADIO_CONTROL_H

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    COMPANION_S3_RADIO_WIFI = 0,
    COMPANION_S3_RADIO_BLUETOOTH
} companion_s3_radio_kind_t;

typedef enum {
    COMPANION_S3_RADIO_STATUS_OFF = 0,
    COMPANION_S3_RADIO_STATUS_ONLINE,
    COMPANION_S3_RADIO_STATUS_DEGRADED,
    COMPANION_S3_RADIO_STATUS_SOFTAP_RECOVERY,
    COMPANION_S3_RADIO_STATUS_ADVERTISING,
    COMPANION_S3_RADIO_STATUS_CONNECTED,
    COMPANION_S3_RADIO_STATUS_UNAVAILABLE
} companion_s3_radio_status_t;

typedef struct {
    bool wifi_enabled;
    companion_s3_radio_status_t wifi_status;
    bool bluetooth_enabled;
    companion_s3_radio_status_t bluetooth_status;
    const char *bluetooth_reason;
} companion_s3_radio_snapshot_t;

typedef struct {
    void *context;
    bool (*observe)(void *context, companion_s3_radio_snapshot_t *snapshot);
    const char *(*set_wifi)(void *context, bool enabled);
    const char *(*set_bluetooth)(void *context, bool enabled);
} companion_s3_radio_control_ops_t;

bool companion_s3_radio_kind_parse(const char *name, companion_s3_radio_kind_t *kind);
const char *companion_s3_radio_kind_name(companion_s3_radio_kind_t kind);
const char *companion_s3_radio_status_name(companion_s3_radio_status_t status);

bool companion_s3_radio_control_observe(const companion_s3_radio_control_ops_t *ops,
                                        companion_s3_radio_snapshot_t *snapshot);

const char *companion_s3_radio_control_set(const companion_s3_radio_control_ops_t *ops,
                                           companion_s3_radio_kind_t kind, bool enabled,
                                           bool via_wifi_lan, companion_s3_radio_snapshot_t *after);

#endif
