#include "s3_cota_pair_usb.h"
#include "sdkconfig.h"

#if defined(CONFIG_COMPANION_COTA_PAIR_PROVISION) && CONFIG_COMPANION_COTA_PAIR_PROVISION
#include "s3_cota_pair_commission.h"
#include "cota_partition_identity.h"
#include "driver/usb_serial_jtag.h"
#include "esp_flash_encrypt.h"
#include "esp_mac.h"
#include "esp_memory_utils.h"
#include "esp_ota_ops.h"
#include "esp_random.h"
#include "esp_secure_boot.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include <stdatomic.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

static companion_s3_pair_commission_t owner;
static companion_s3_pair_commission_config_t config;
static companion_s3_pair_usb_idle_fn idle;
static void *idle_context;
static atomic_bool busy;
static bool usb_owned;
static uint8_t input[COMPANION_S3_PAIR_COMMAND_BYTES];
static size_t used;
static uint32_t requested_ms;
static uint32_t observed_stage, observed_gate, status_at_ms, received_bytes;
static bool status_sent, blocked_reported, observation_ready;

static void status_send(uint32_t now_ms, unsigned reason) {
    char line[192];
    if (!usb_owned || !observation_ready || owner.awaiting)
        return;
    const int bytes =
        snprintf(line, sizeof(line),
                 "{\"level\":\"info\",\"event\":\"s3_cota_maintenance\",\"ts_ms\":%lu,"
                 "\"boot_stage\":%lu,\"gate\":%lu,\"rx\":%lu,\"reason\":%u}\n",
                 (unsigned long)now_ms, (unsigned long)observed_stage, (unsigned long)observed_gate,
                 (unsigned long)received_bytes, reason);
    if (bytes > 0 && (size_t)bytes < sizeof(line) &&
        usb_serial_jtag_write_bytes(line, (size_t)bytes, 0U) == bytes) {
        status_sent = true;
        status_at_ms = now_ms;
    }
}

void companion_s3_pair_usb_observe(uint32_t now_ms, uint32_t stage, uint32_t gate) {
    observation_ready = true;
    const bool changed = stage != observed_stage;
    observed_stage = stage;
    observed_gate = gate;
    if (!atomic_load(&busy) && (changed || !status_sent || now_ms - status_at_ms >= 5000U))
        status_send(now_ms, 0U);
}

static bool decode(const char *hex, uint8_t *out, size_t bytes) {
    if (strlen(hex) != bytes * 2U)
        return false;
    for (size_t i = 0U; i < bytes; ++i) {
        unsigned value = 0U;
        for (unsigned j = 0U; j < 2U; ++j) {
            const char c = hex[2U * i + j];
            if (c >= '0' && c <= '9')
                value = (value << 4U) | (unsigned)(c - '0');
            else if (c >= 'a' && c <= 'f')
                value = (value << 4U) | (unsigned)(c - 'a' + 10);
            else
                return false;
        }
        out[i] = (uint8_t)value;
    }
    return true;
}
static uint32_t crc32(const uint8_t *p, size_t bytes) {
    uint32_t crc = UINT32_MAX;
    for (size_t i = 0U; i < bytes; ++i) {
        crc ^= p[i];
        for (unsigned bit = 0U; bit < 8U; ++bit)
            crc = (crc >> 1U) ^ ((crc & 1U) != 0U ? UINT32_C(0xedb88320) : 0U);
    }
    return ~crc;
}
static bool probe_valid(void) {
    const uint32_t crc = (uint32_t)input[20] | (uint32_t)input[21] << 8U |
                         (uint32_t)input[22] << 16U | (uint32_t)input[23] << 24U;
    return memcmp(input, "CPQ1", 4U) == 0 && crc == crc32(input, 20U);
}
static void reset_exchange(void) {
    companion_s3_pair_commission_clear(&owner);
    memset(input, 0, sizeof(input));
    used = 0U;
    atomic_store(&busy, false);
}
static bool clock_now(void *context, uint32_t *now_ms) {
    (void)context;
    *now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    return true;
}
static bool eligible(void *context, const s3_cota_pair_record_t *record) {
    (void)context;
    const uint8_t stack_probe = 0U;
    uint8_t mac[6];
    if (!usb_owned || !atomic_load(&busy) || idle == NULL || !esp_ptr_internal(&stack_probe) ||
        !esp_secure_boot_enabled() || !esp_flash_encryption_enabled() ||
        esp_get_flash_encryption_mode() != ESP_FLASH_ENC_MODE_RELEASE ||
        esp_read_mac(mac, ESP_MAC_BASE) != ESP_OK || memcmp(mac, config.s3_mac, 6U) != 0 ||
        !idle(idle_context))
        return false;
    return record == NULL || (record->generation == config.generation &&
                              memcmp(record->key_id, config.key_id, 8U) == 0 &&
                              memcmp(record->s3_mac, config.s3_mac, 6U) == 0 &&
                              memcmp(record->u5_uid, config.u5_uid, 12U) == 0);
}
static int random_bytes(void *context, unsigned char *out, size_t bytes) {
    (void)context;
    int8_t power;
    wifi_mode_t mode;
    /* These read-only SDK calls prove Wi-Fi is currently started; the active
     * RF entropy source is required by esp_fill_random. Do not turn on the
     * bootloader entropy source alongside the product's Wi-Fi/ADC owners. */
    if (!eligible(NULL, NULL) || esp_wifi_get_mode(&mode) != ESP_OK || mode == WIFI_MODE_NULL ||
        esp_wifi_get_max_tx_power(&power) != ESP_OK)
        return -1;
    esp_fill_random(out, bytes);
    return 0;
}
static companion_s3_cota_pair_install_result_t
install(void *context, const s3_cota_pair_record_t *record,
        companion_s3_cota_pair_install_guard_fn guard, void *guard_context) {
    (void)context;
    return companion_s3_cota_pair_record_install(record, guard, guard_context);
}
static bool read_pair(void *context, s3_cota_pair_record_t *record) {
    (void)context;
    companion_s3_cota_pair_record_store_t readback = {0};
    const bool ok = companion_s3_cota_pair_record_load(&readback);
    if (ok)
        *record = readback.record;
    companion_s3_cota_pair_record_clear(&readback);
    return ok;
}

bool companion_s3_pair_usb_init(companion_s3_pair_usb_idle_fn local_idle, void *context) {
#if defined(CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG_ENABLED) &&                                         \
    CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG_ENABLED
    /* The console writes independently of this driver and can split binary
     * frames. Maintenance builds retain UART logs and disable USB console. */
    (void)local_idle;
    (void)context;
    return false;
#endif
    if (usb_owned || local_idle == NULL || usb_serial_jtag_is_driver_installed())
        return false;
    config.generation = CONFIG_COMPANION_COTA_PAIR_GENERATION;
    if (config.generation == 0U ||
        !decode(CONFIG_COMPANION_COTA_PAIR_HOST_PUBLIC, config.host_public, 65U) ||
        !decode(CONFIG_COMPANION_COTA_PAIR_BINDING, config.binding, 32U) ||
        !decode(CONFIG_COMPANION_COTA_PAIR_KEY_ID, config.key_id, 8U) ||
        !decode(CONFIG_COMPANION_COTA_PAIR_S3_MAC, config.s3_mac, 6U) ||
        !decode(CONFIG_COMPANION_COTA_PAIR_U5_UID, config.u5_uid, 12U))
        return false;
    usb_serial_jtag_driver_config_t usb = {.tx_buffer_size = 512U, .rx_buffer_size = 256U};
    if (usb_serial_jtag_driver_install(&usb) != ESP_OK)
        return false;
    idle = local_idle;
    idle_context = context;
    usb_owned = true;
    status_sent = blocked_reported = observation_ready = false;
    received_bytes = 0U;
    config.eligible = eligible;
    config.clock = clock_now;
    config.random = random_bytes;
    config.install = install;
    config.read = read_pair;
    reset_exchange();
    return true;
}

bool companion_s3_pair_usb_busy(void) { return atomic_load(&busy); }

bool companion_s3_pair_usb_poll(uint32_t now_ms) {
    if (!usb_owned)
        return false;
    if (atomic_load(&busy) &&
        (uint32_t)(now_ms - requested_ms) > COMPANION_S3_PAIR_COMMAND_TIMEOUT_MS) {
        reset_exchange();
        return false;
    }
    /* One fixed packet maximum per main-loop visit. No wait for serial data. */
    for (unsigned count = 0U; count < COMPANION_S3_PAIR_COMMAND_BYTES; ++count) {
        const size_t expected =
            owner.awaiting ? COMPANION_S3_PAIR_COMMAND_BYTES : COMPANION_S3_PAIR_PROBE_BYTES;
        if (used == expected)
            break;
        if (usb_serial_jtag_read_bytes(input + used, 1U, 0U) != 1)
            break;
        ++used;
        ++received_bytes;
        if (!owner.awaiting && used >= 4U && memcmp(input, "CPQ1", 4U) != 0) {
            memmove(input, input + 1U, --used);
        }
        if (!owner.awaiting && used == COMPANION_S3_PAIR_PROBE_BYTES) {
            if (!probe_valid()) {
                used = 0U;
                continue;
            }
            requested_ms = now_ms;
            blocked_reported = false;
            atomic_store(&busy, true);
            break;
        }
    }
    if (!atomic_load(&busy))
        return false;
    if (!owner.awaiting) {
        if (!eligible(NULL, NULL)) {
            if (!blocked_reported && now_ms - requested_ms >= 500U) {
                blocked_reported = true;
                status_send(now_ms, 1U);
            }
            return true; /* Existing owner must drain first; no gate relaxed. */
        }
        uint8_t source[32], hello[COMPANION_S3_PAIR_HELLO_BYTES];
        uint32_t image_bytes;
        unsigned reason = 0U;
        if (!companion_s3_cota_partition_identity(esp_ota_get_running_partition(), 0U, source,
                                                  &image_bytes))
            reason = 2U;
        else if (!companion_s3_pair_commission_begin(&owner, &config, source, input, hello))
            reason = 3U;
        else if (usb_serial_jtag_write_bytes(hello, sizeof(hello), pdMS_TO_TICKS(100U)) !=
                 (int)sizeof(hello))
            reason = 4U;
        if (reason != 0U) {
            reset_exchange();
            status_send(now_ms, reason);
            return false;
        }
        used = 0U;
        return true;
    }
    if (used == COMPANION_S3_PAIR_COMMAND_BYTES) {
        uint8_t result[COMPANION_S3_PAIR_RESULT_BYTES];
        const bool produced = companion_s3_pair_commission_apply(&owner, input, result);
        const bool durable = produced && (result[5] == COMPANION_S3_COTA_PAIR_INSTALL_PRESENT ||
                                          result[5] == COMPANION_S3_COTA_PAIR_INSTALL_INSTALLED);
        if (produced) {
            (void)usb_serial_jtag_write_bytes(result, sizeof(result), pdMS_TO_TICKS(100U));
            (void)usb_serial_jtag_wait_tx_done(pdMS_TO_TICKS(200U));
        }
        reset_exchange();
        /* Both copies are already independently proven. Reboot this same
         * image so every session/sub-owner reads the protected pair at startup.
         * A lost result is recovered by another exact-custody PRESENT exchange. */
        if (durable)
            esp_restart();
    }
    return atomic_load(&busy);
}
#else
void companion_s3_pair_usb_observe(uint32_t now_ms, uint32_t stage, uint32_t gate) {
    (void)now_ms;
    (void)stage;
    (void)gate;
}
bool companion_s3_pair_usb_init(companion_s3_pair_usb_idle_fn local_idle, void *context) {
    (void)local_idle;
    (void)context;
    return false;
}
bool companion_s3_pair_usb_poll(uint32_t now_ms) {
    (void)now_ms;
    return false;
}
bool companion_s3_pair_usb_busy(void) { return false; }
#endif
