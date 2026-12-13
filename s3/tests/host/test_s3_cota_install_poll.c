#include "cota_partition_identity.h"
#include "esp_flash_encrypt.h"
#include "esp_image_format.h"
#include "esp_ota_ops.h"
#include "esp_secure_boot.h"
#include "s3_cota_session_owner.h"
#include "s3_cota_snapshot.h"
#include "s3_u5_uart_multiplexer.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static const esp_partition_t slot = {.address = 0x410000U,
                                     .size = 8192U,
                                     .type = ESP_PARTITION_TYPE_APP,
                                     .subtype = ESP_PARTITION_SUBTYPE_APP_OTA_0};
static uint32_t now_ms;
static unsigned measurements, sends;

const esp_partition_t *esp_ota_get_running_partition(void) { return &slot; }
bool esp_secure_boot_enabled(void) { return true; }
bool esp_flash_encryption_enabled(void) { return true; }
esp_flash_enc_mode_t esp_get_flash_encryption_mode(void) { return ESP_FLASH_ENC_MODE_RELEASE; }

esp_err_t esp_image_verify(esp_image_load_mode_t mode, const esp_partition_pos_t *position,
                           esp_image_metadata_t *metadata) {
    assert(mode == ESP_IMAGE_VERIFY_SILENT && position->offset == slot.address);
    *metadata = (esp_image_metadata_t){
        .start_addr = slot.address,
        .image = {.magic = ESP_IMAGE_HEADER_MAGIC, .segment_count = 2U, .hash_appended = 1U},
        .image_len = slot.size,
    };
    ++measurements;
    now_ms += 1517U; /* With the 20 ms service turn this gives the observed 1537 ms gap. */
    return ESP_OK;
}

esp_err_t esp_partition_read(const esp_partition_t *part, size_t offset, void *out, size_t bytes) {
    assert(part == &slot && offset + bytes <= slot.size);
    memset(out, 0x53, bytes);
    return ESP_OK;
}

static bool read_clock(void *context, uint32_t *out) {
    (void)context;
    *out = now_ms;
    return true;
}

static bool send_request(void *context, const uint8_t *wire, size_t bytes) {
    (void)context;
    assert(bytes == 52U && wire[4] == COMPANION_S3_COTA_OP_SNAPSHOT);
    ++sends;
    return true;
}

static size_t peer_reply(const companion_s3_cota_session_owner_t *owner, uint32_t sequence,
                         uint8_t *wire) {
    companion_s3_cota_snapshot_t snapshot = {.flags = 23U,
                                             .active_transaction = 7U,
                                             .security_counter = 36U,
                                             .rollback_floor = 36U,
                                             .trust_epoch = 1U,
                                             .observed_timestamp_ms = 1U,
                                             .image_sha256 = {1U},
                                             .trust_sha256 = {2U},
                                             .active_package_sha256 = {3U},
                                             .hardware = "STM32U575",
                                             .version = "u5-1.0.26"};
    uint8_t payload[COMPANION_S3_COTA_SNAPSHOT_BYTES];
    size_t length;
    assert(companion_s3_cota_snapshot_encode(&snapshot, payload, sizeof(payload), &length));
    s3_cota_auth_frame_t reply = {.operation = COMPANION_S3_COTA_OP_SNAPSHOT,
                                  .transaction = 7U,
                                  .sequence = sequence,
                                  .flags = 1U,
                                  .payload = payload,
                                  .payload_length = length};
    memcpy(reply.session, owner->session, sizeof(reply.session));
    return s3_cota_auth_encode(&reply, owner->auth_rx_key, S3_COTA_AUTH_U5_TO_S3, wire, 340U);
}

int main(void) {
    companion_s3_cota_session_owner_t owner = {
        .initialized = true,
        .authenticated = true,
        .state = COMPANION_S3_COTA_SESSION_ESTABLISHED,
        .config = {.clock = read_clock, .send = send_request},
        .session = {1U},
        .auth_tx_key = {2U},
        .auth_rx_key = {3U},
        .next_sequence = 3927U};
    companion_s3_u5_uart_multiplexer_t mux;
    companion_s3_u5_uart_multiplexer_init(&mux);
    uint8_t stream[680], frame[COMPANION_S3_COTA_FRAME_BYTES], digest[32];
    size_t length;
    const uint32_t timeout = COMPANION_S3_COTA_HELLO_TIMEOUT_MS;
#ifndef COMPANION_COTA_PRE_REPAIR_REPLAY
    assert(companion_s3_cota_measure_running_image());
#endif
    /* One authenticated duplicate ahead of the current reply in the UART FIFO. */
    assert(companion_s3_cota_session_owner_request(&owner, COMPANION_S3_COTA_OP_SNAPSHOT, 7U, NULL,
                                                   0U, timeout));
    assert(peer_reply(&owner, 3927U, stream) == 340U);
    assert(companion_s3_cota_session_owner_receive(&owner, stream, 340U));
    assert(companion_s3_cota_session_owner_take_response(&owner, frame, sizeof(frame), &length));
    assert(peer_reply(&owner, 3928U, stream + 340U) == 340U);
    sends = 0U;
    const uint32_t start_ms = now_ms;
    assert(companion_s3_cota_session_owner_request(&owner, COMPANION_S3_COTA_OP_SNAPSHOT, 7U, NULL,
                                                   0U, timeout));
    for (size_t offset = 0U; offset < sizeof(stream); offset += 128U) {
        const size_t left = sizeof(stream) - offset;
        assert(companion_s3_u5_uart_multiplexer_push(&mux, stream + offset,
                                                     left < 128U ? left : 128U));
        while (companion_s3_u5_uart_multiplexer_take_cota(&mux, frame, sizeof(frame), &length)) {
            assert(companion_s3_cota_session_owner_receive(&owner, frame, length));
        }
        assert(companion_s3_cota_partition_identity(&slot, 0U, digest, NULL));
        now_ms += 20U;
        if (!companion_s3_cota_session_owner_poll(&owner)) {
            break;
        }
    }
    assert(mux.invalid_frame_count == 0U && mux.discarded_byte_count == 0U);
#ifdef COMPANION_COTA_PRE_REPAIR_REPLAY
    assert(companion_s3_cota_session_owner_needs_recovery(&owner) && sends == 4U);
#else
    assert(companion_s3_cota_session_owner_take_response(&owner, frame, sizeof(frame), &length));
    assert(length == 340U && memcmp(frame, stream + 340U, length) == 0);
    assert(measurements == 1U && sends == 1U && now_ms - start_ms < timeout);
#endif
    printf("tx=7 sequence=3928 bytes=340 sends=%u measurements=%u elapsed_ms=%lu recovery=%u\n",
           sends, measurements, (unsigned long)(now_ms - start_ms),
           (unsigned)companion_s3_cota_session_owner_needs_recovery(&owner));
    return 0;
}
