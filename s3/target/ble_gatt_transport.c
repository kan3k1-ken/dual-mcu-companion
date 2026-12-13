#include "ble_gatt_transport.h"

#include <string.h>

#if defined(ESP_PLATFORM) && CONFIG_BT_ENABLED && CONFIG_BT_NIMBLE_ENABLED
#include "esp_log.h"
#include "esp_timer.h"
#include "host/ble_gap.h"
#include "host/ble_gatt.h"
#include "host/ble_hs.h"
#include "host/ble_store.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "os/os_mbuf.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

extern void ble_store_config_init(void);
#endif

#define COMPANION_S3_BLE_GATT_TRANSPORT_HALF_RANGE (0x7FFFFFFFUL)

static companion_s3_ble_gatt_transport_reason_t
protocol_reason(companion_s3_ble_gatt_protocol_reason_t reason) {
    switch (reason) {
    case COMPANION_S3_BLE_GATT_PROTOCOL_OK:
        return COMPANION_S3_BLE_GATT_TRANSPORT_OK;
    case COMPANION_S3_BLE_GATT_PROTOCOL_NOT_CONNECTED:
        return COMPANION_S3_BLE_GATT_TRANSPORT_NOT_CONNECTED;
    case COMPANION_S3_BLE_GATT_PROTOCOL_AUTH_REQUIRED:
        return COMPANION_S3_BLE_GATT_TRANSPORT_AUTH_REQUIRED;
    case COMPANION_S3_BLE_GATT_PROTOCOL_POP_REJECTED:
        return COMPANION_S3_BLE_GATT_TRANSPORT_POP_REJECTED;
    case COMPANION_S3_BLE_GATT_PROTOCOL_REPLAY:
        return COMPANION_S3_BLE_GATT_TRANSPORT_REPLAY;
    case COMPANION_S3_BLE_GATT_PROTOCOL_STALE:
        return COMPANION_S3_BLE_GATT_TRANSPORT_STALE;
    case COMPANION_S3_BLE_GATT_PROTOCOL_BOUNDS:
        return COMPANION_S3_BLE_GATT_TRANSPORT_BOUNDS;
    case COMPANION_S3_BLE_GATT_PROTOCOL_INVALID_FRAME:
    case COMPANION_S3_BLE_GATT_PROTOCOL_UNSUPPORTED:
    case COMPANION_S3_BLE_GATT_PROTOCOL_INVALID_ARGUMENT:
    default:
        return COMPANION_S3_BLE_GATT_TRANSPORT_INVALID_FRAME;
    }
}

static void wipe(void *buffer, size_t length) {
    volatile uint8_t *bytes = (volatile uint8_t *)buffer;

    if (bytes == NULL) {
        return;
    }
    while (length-- > 0U) {
        *bytes++ = 0U;
    }
}

#if defined(ESP_PLATFORM) && CONFIG_BT_ENABLED && CONFIG_BT_NIMBLE_ENABLED

static const char *const BLE_GATT_TAG = "companion_ble_gatt";
static companion_s3_ble_gatt_transport_t *active_transport;
static uint8_t own_address_type;
static uint16_t challenge_value_handle;
static uint16_t pop_value_handle;
static uint16_t provisioning_value_handle;

static const ble_uuid128_t companion_service_uuid = BLE_UUID128_INIT(
    0x6e, 0xb8, 0x42, 0x51, 0xa1, 0x7d, 0x4e, 0x8e, 0x8b, 0x0a, 0xa2, 0x2f, 0x14, 0x01, 0x00, 0x01);
static const ble_uuid128_t challenge_uuid = BLE_UUID128_INIT(
    0x6e, 0xb8, 0x42, 0x51, 0xa1, 0x7d, 0x4e, 0x8e, 0x8b, 0x0a, 0xa2, 0x2f, 0x14, 0x01, 0x00, 0x02);
static const ble_uuid128_t pop_uuid = BLE_UUID128_INIT(
    0x6e, 0xb8, 0x42, 0x51, 0xa1, 0x7d, 0x4e, 0x8e, 0x8b, 0x0a, 0xa2, 0x2f, 0x14, 0x01, 0x00, 0x03);
static const ble_uuid128_t provisioning_uuid = BLE_UUID128_INIT(
    0x6e, 0xb8, 0x42, 0x51, 0xa1, 0x7d, 0x4e, 0x8e, 0x8b, 0x0a, 0xa2, 0x2f, 0x14, 0x01, 0x00, 0x04);

static int map_att_error(companion_s3_ble_gatt_transport_reason_t reason) {
    switch (reason) {
    case COMPANION_S3_BLE_GATT_TRANSPORT_SECURITY_REQUIRED:
        return BLE_ATT_ERR_INSUFFICIENT_AUTHEN;
    case COMPANION_S3_BLE_GATT_TRANSPORT_BOUNDS:
        return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    case COMPANION_S3_BLE_GATT_TRANSPORT_BUSY:
    case COMPANION_S3_BLE_GATT_TRANSPORT_NOT_CONNECTED:
        return BLE_ATT_ERR_UNLIKELY;
    case COMPANION_S3_BLE_GATT_TRANSPORT_OK:
        return 0;
    default:
        return BLE_ATT_ERR_UNLIKELY;
    }
}

static bool secure_connection(uint16_t conn_handle) {
    struct ble_gap_conn_desc descriptor;

    /* NoInputNoOutput pairing cannot provide link-level MITM.  The encrypted
     * Secure Connections link protects the frame in transit; the application
     * Proof-of-Possession check below authenticates the peer identity. */
    return ble_gap_conn_find(conn_handle, &descriptor) == 0 && descriptor.sec_state.encrypted;
}

static int gatt_access_cb(uint16_t conn_handle, uint16_t attr_handle,
                          struct ble_gatt_access_ctxt *ctxt, void *arg) {
    uint8_t wire[COMPANION_S3_BLE_GATT_MAX_FRAME_SIZE];
    size_t length;
    uint32_t now_ms;
    companion_s3_ble_gatt_transport_reason_t reason;

    (void)arg;
    if (active_transport == NULL || ctxt == NULL) {
        return BLE_ATT_ERR_UNLIKELY;
    }
    if (ctxt->op == BLE_GATT_ACCESS_OP_READ_CHR && attr_handle == challenge_value_handle) {
        uint8_t challenge[COMPANION_S3_BLE_GATT_CHALLENGE_SIZE];
        uint32_t challenge_nonce;

        if (companion_s3_ble_gatt_transport_read_challenge(active_transport, challenge,
                                                           sizeof(challenge), &challenge_nonce) !=
                COMPANION_S3_BLE_GATT_TRANSPORT_OK ||
            os_mbuf_append(ctxt->om, challenge, sizeof(challenge)) != 0) {
            wipe(challenge, sizeof(challenge));
            return BLE_ATT_ERR_UNLIKELY;
        }
        (void)challenge_nonce;
        wipe(challenge, sizeof(challenge));
        return 0;
    }
    if (ctxt->op != BLE_GATT_ACCESS_OP_WRITE_CHR ||
        (attr_handle != pop_value_handle && attr_handle != provisioning_value_handle)) {
        return BLE_ATT_ERR_UNLIKELY;
    }
    if (!secure_connection(conn_handle)) {
        return BLE_ATT_ERR_INSUFFICIENT_AUTHEN;
    }
    /* GATT writes may arrive as a chained mbuf.  om_len is only the current
     * segment; use the packet length so the bounded copy validates and
     * forwards the complete frame rather than silently truncating it. */
    length = OS_MBUF_PKTLEN(ctxt->om);
    if (length == 0U || length > sizeof(wire) || os_mbuf_copydata(ctxt->om, 0, length, wire) != 0) {
        wipe(wire, sizeof(wire));
        return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    }
    now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    reason = companion_s3_ble_gatt_transport_receive_write(active_transport, conn_handle, now_ms,
                                                           true, wire, length);
    wipe(wire, sizeof(wire));
    return map_att_error(reason);
}

static const struct ble_gatt_svc_def gatt_services[] = {
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = &companion_service_uuid.u,
        .characteristics =
            (struct ble_gatt_chr_def[]){
                {.uuid = &challenge_uuid.u,
                 .access_cb = gatt_access_cb,
                 .flags = BLE_GATT_CHR_F_READ,
                 .val_handle = &challenge_value_handle},
                {.uuid = &pop_uuid.u,
                 .access_cb = gatt_access_cb,
                 .flags = BLE_GATT_CHR_F_WRITE,
                 .val_handle = &pop_value_handle},
                {.uuid = &provisioning_uuid.u,
                 .access_cb = gatt_access_cb,
                 .flags = BLE_GATT_CHR_F_WRITE,
                 .val_handle = &provisioning_value_handle},
                {0},
            },
    },
    {0},
};

static void start_advertising(void);

static int gap_event_handler(struct ble_gap_event *event, void *arg) {
    (void)arg;
    if (event == NULL || active_transport == NULL) {
        return BLE_HS_EINVAL;
    }
    switch (event->type) {
    case BLE_GAP_EVENT_CONNECT:
        if (event->connect.status == 0) {
            const uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
            if (companion_s3_ble_gatt_transport_connect(active_transport,
                                                        event->connect.conn_handle, now_ms) !=
                COMPANION_S3_BLE_GATT_TRANSPORT_OK) {
                (void)ble_gap_terminate(event->connect.conn_handle, BLE_ERR_REM_USER_CONN_TERM);
            }
        } else {
            start_advertising();
        }
        return 0;
    case BLE_GAP_EVENT_DISCONNECT:
        companion_s3_ble_gatt_transport_disconnect(active_transport);
        start_advertising();
        return 0;
    case BLE_GAP_EVENT_ADV_COMPLETE:
        start_advertising();
        return 0;
    default:
        return 0;
    }
}

static void start_advertising(void) {
    struct ble_hs_adv_fields fields = {0};
    struct ble_gap_adv_params parameters = {0};
    const char *name = ble_svc_gap_device_name();

    fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    fields.name = (uint8_t *)(name == NULL ? "Companion" : name);
    fields.name_len = strlen((const char *)fields.name);
    fields.name_is_complete = 1;
    parameters.conn_mode = BLE_GAP_CONN_MODE_UND;
    parameters.disc_mode = BLE_GAP_DISC_MODE_GEN;
    if (ble_gap_adv_set_fields(&fields) == 0) {
        (void)ble_gap_adv_start(own_address_type, NULL, BLE_HS_FOREVER, &parameters,
                                gap_event_handler, NULL);
    }
}

static void on_stack_reset(int reason) { ESP_LOGW(BLE_GATT_TAG, "NimBLE reset reason=%d", reason); }

static void on_stack_sync(void) {
    if (ble_hs_id_infer_auto(0, &own_address_type) == 0) {
        start_advertising();
    }
}

static void nimble_host_task(void *argument) {
    (void)argument;
    nimble_port_run();
    nimble_port_freertos_deinit();
}

static bool platform_start(companion_s3_ble_gatt_transport_t *transport) {
    active_transport = transport;
    if (nimble_port_init() != ESP_OK) {
        active_transport = NULL;
        return false;
    }
    ble_svc_gap_init();
    ble_svc_gatt_init();
    if (ble_gatts_count_cfg(gatt_services) != 0 || ble_gatts_add_svcs(gatt_services) != 0) {
        nimble_port_deinit();
        active_transport = NULL;
        return false;
    }
    (void)ble_svc_gap_device_name_set("Companion");
    ble_hs_cfg.reset_cb = on_stack_reset;
    ble_hs_cfg.sync_cb = on_stack_sync;
    ble_hs_cfg.gatts_register_cb = NULL;
    ble_hs_cfg.store_status_cb = ble_store_util_status_rr;
    ble_hs_cfg.sm_io_cap = BLE_HS_IO_NO_INPUT_OUTPUT;
    ble_hs_cfg.sm_bonding = 1;
    /* NoInputNoOutput cannot perform link-level MITM pairing.  The
     * authenticated application-layer PoP below is the identity gate; the
     * link still uses Secure Connections and bonding for confidentiality. */
    ble_hs_cfg.sm_mitm = 0;
    ble_hs_cfg.sm_sc = 1;
    ble_store_config_init();
    nimble_port_freertos_init(nimble_host_task);
    return true;
}

static void platform_stop(void) {
    nimble_port_stop();
    nimble_port_deinit();
    active_transport = NULL;
}

#else

static void platform_stop(void) {}

#endif

bool companion_s3_ble_gatt_transport_init(companion_s3_ble_gatt_transport_t *transport,
                                          const companion_s3_ble_gatt_transport_config_t *config) {
    if (transport == NULL || config == NULL || config->random == NULL ||
        config->provider_ready == NULL || config->verify_pop == NULL || config->handoff == NULL ||
        config->challenge_ttl_ms == 0U) {
        return false;
    }
    (void)memset(transport, 0, sizeof(*transport));
    transport->config = *config;
    if (!companion_s3_ble_gatt_session_init(&transport->session, config->challenge_ttl_ms)) {
        return false;
    }
    transport->state = COMPANION_S3_BLE_GATT_TRANSPORT_IDLE;
    transport->initialized = true;
    return true;
}

bool companion_s3_ble_gatt_transport_start(companion_s3_ble_gatt_transport_t *transport) {
    if (transport == NULL || !transport->initialized ||
        transport->state == COMPANION_S3_BLE_GATT_TRANSPORT_FAULT) {
        return false;
    }
    /* Advertising is a privileged ingress.  A callback can be present while
     * its target-owned secret has not been loaded; remain idle in that case
     * instead of exposing a service that can never authenticate safely. */
    if (transport->config.provider_ready == NULL ||
        !transport->config.provider_ready(transport->config.context)) {
        transport->started = false;
        transport->state = COMPANION_S3_BLE_GATT_TRANSPORT_IDLE;
        return false;
    }
#if defined(ESP_PLATFORM) && CONFIG_BT_ENABLED && CONFIG_BT_NIMBLE_ENABLED
    if (!platform_start(transport)) {
        transport->state = COMPANION_S3_BLE_GATT_TRANSPORT_FAULT;
        return false;
    }
#endif
    transport->started = true;
    transport->state = COMPANION_S3_BLE_GATT_TRANSPORT_ADVERTISING;
    return true;
}

bool companion_s3_ble_gatt_transport_stop(companion_s3_ble_gatt_transport_t *transport) {
    if (transport == NULL || !transport->initialized) {
        return false;
    }
    companion_s3_ble_gatt_session_disconnect(&transport->session);
    platform_stop();
    transport->started = false;
    transport->state = COMPANION_S3_BLE_GATT_TRANSPORT_STOPPED;
    return true;
}

companion_s3_ble_gatt_transport_reason_t
companion_s3_ble_gatt_transport_connect(companion_s3_ble_gatt_transport_t *transport,
                                        uint32_t peer_id, uint32_t now_ms) {
    if (transport == NULL || !transport->initialized) {
        return COMPANION_S3_BLE_GATT_TRANSPORT_NOT_INITIALIZED;
    }
    if (!transport->started) {
        return COMPANION_S3_BLE_GATT_TRANSPORT_NOT_STARTED;
    }
    if (transport->state != COMPANION_S3_BLE_GATT_TRANSPORT_ADVERTISING) {
        return COMPANION_S3_BLE_GATT_TRANSPORT_BUSY;
    }
    if (!companion_s3_ble_gatt_session_connect(&transport->session, peer_id, now_ms,
                                               transport->config.random,
                                               transport->config.context)) {
        transport->state = COMPANION_S3_BLE_GATT_TRANSPORT_FAULT;
        return COMPANION_S3_BLE_GATT_TRANSPORT_UNAVAILABLE;
    }
    transport->state = COMPANION_S3_BLE_GATT_TRANSPORT_CONNECTED;
    return COMPANION_S3_BLE_GATT_TRANSPORT_OK;
}

void companion_s3_ble_gatt_transport_disconnect(companion_s3_ble_gatt_transport_t *transport) {
    if (transport == NULL || !transport->initialized) {
        return;
    }
    companion_s3_ble_gatt_session_disconnect(&transport->session);
    transport->state = transport->started ? COMPANION_S3_BLE_GATT_TRANSPORT_ADVERTISING
                                          : COMPANION_S3_BLE_GATT_TRANSPORT_STOPPED;
}

companion_s3_ble_gatt_transport_reason_t
companion_s3_ble_gatt_transport_read_challenge(const companion_s3_ble_gatt_transport_t *transport,
                                               uint8_t *challenge, size_t challenge_capacity,
                                               uint32_t *challenge_nonce) {
    if (transport == NULL || challenge == NULL || challenge_nonce == NULL) {
        return COMPANION_S3_BLE_GATT_TRANSPORT_INVALID_ARGUMENT;
    }
    if (!transport->initialized) {
        return COMPANION_S3_BLE_GATT_TRANSPORT_NOT_INITIALIZED;
    }
    if (transport->state != COMPANION_S3_BLE_GATT_TRANSPORT_CONNECTED) {
        return COMPANION_S3_BLE_GATT_TRANSPORT_NOT_CONNECTED;
    }
    return companion_s3_ble_gatt_session_get_challenge(&transport->session, challenge,
                                                       challenge_capacity, challenge_nonce)
               ? COMPANION_S3_BLE_GATT_TRANSPORT_OK
               : COMPANION_S3_BLE_GATT_TRANSPORT_NOT_CONNECTED;
}

companion_s3_ble_gatt_transport_reason_t companion_s3_ble_gatt_transport_receive_write(
    companion_s3_ble_gatt_transport_t *transport, uint32_t peer_id, uint32_t now_ms,
    bool encrypted_and_authenticated, const uint8_t *wire, size_t wire_length) {
    companion_s3_ble_gatt_frame_t frame;
    uint8_t payload[COMPANION_S3_BLE_GATT_MAX_PAYLOAD_SIZE];
    size_t payload_length = 0U;
    companion_s3_ble_gatt_protocol_reason_t protocol_result;
    bool handed_off;

    if (transport == NULL || wire == NULL || wire_length == 0U) {
        return COMPANION_S3_BLE_GATT_TRANSPORT_INVALID_ARGUMENT;
    }
    if (!transport->initialized) {
        return COMPANION_S3_BLE_GATT_TRANSPORT_NOT_INITIALIZED;
    }
    if (transport->state != COMPANION_S3_BLE_GATT_TRANSPORT_CONNECTED ||
        peer_id != transport->session.peer_id) {
        return COMPANION_S3_BLE_GATT_TRANSPORT_NOT_CONNECTED;
    }
    if (!encrypted_and_authenticated) {
        return COMPANION_S3_BLE_GATT_TRANSPORT_SECURITY_REQUIRED;
    }
    if (!companion_s3_ble_gatt_frame_decode(wire, wire_length, &frame)) {
        return COMPANION_S3_BLE_GATT_TRANSPORT_INVALID_FRAME;
    }
    if (frame.operation == COMPANION_S3_BLE_GATT_OPERATION_POP_RESPONSE) {
        return protocol_reason(companion_s3_ble_gatt_session_accept_pop(
            &transport->session, &frame, now_ms, transport->config.verify_pop,
            transport->config.context));
    }
    if (frame.operation != COMPANION_S3_BLE_GATT_OPERATION_PROVISIONING_WRITE) {
        return COMPANION_S3_BLE_GATT_TRANSPORT_INVALID_FRAME;
    }
    protocol_result = companion_s3_ble_gatt_session_accept_request(
        &transport->session, &frame, now_ms, payload, sizeof(payload), &payload_length);
    if (protocol_result != COMPANION_S3_BLE_GATT_PROTOCOL_OK) {
        wipe(payload, sizeof(payload));
        return protocol_reason(protocol_result);
    }
    handed_off = transport->config.handoff(transport->config.context, peer_id, now_ms, payload,
                                           payload_length);
    wipe(payload, sizeof(payload));
    return handed_off ? COMPANION_S3_BLE_GATT_TRANSPORT_OK
                      : COMPANION_S3_BLE_GATT_TRANSPORT_HANDOFF_REJECTED;
}

bool companion_s3_ble_gatt_transport_step(companion_s3_ble_gatt_transport_t *transport,
                                          uint32_t now_ms) {
    uint32_t elapsed;

    if (transport == NULL || !transport->initialized || now_ms == 0U) {
        return false;
    }
    elapsed = now_ms - transport->session.challenge_expires_ms;
    if (transport->state != COMPANION_S3_BLE_GATT_TRANSPORT_CONNECTED ||
        companion_s3_ble_gatt_session_is_authenticated(&transport->session) ||
        elapsed >= COMPANION_S3_BLE_GATT_TRANSPORT_HALF_RANGE) {
        return true;
    }
    companion_s3_ble_gatt_transport_disconnect(transport);
    return true;
}

companion_s3_ble_gatt_transport_state_t
companion_s3_ble_gatt_transport_state(const companion_s3_ble_gatt_transport_t *transport) {
    return transport == NULL ? COMPANION_S3_BLE_GATT_TRANSPORT_FAULT : transport->state;
}
