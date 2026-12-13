#ifndef U5_OTA_TRANSPORT_H
#define U5_OTA_TRANSPORT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_U5_OTA_TRANSPORT_SOF 0xA5U
#define COMPANION_U5_OTA_TRANSPORT_MAX_PAYLOAD 512U
#define COMPANION_U5_OTA_TRANSPORT_MAX_RETRIES 3U
#define COMPANION_U5_OTA_RATE_INITIAL 115200UL
#define COMPANION_U5_OTA_RATE_NEGOTIATED 460800UL
#define COMPANION_U5_OTA_CONTROL_FRAME_BYTES 10U
#define COMPANION_U5_OTA_TRANSPORT_MAX_TIMEOUT_MS 60000UL

typedef enum {
    COMPANION_U5_OTA_TRANSPORT_IDLE = 0,
    COMPANION_U5_OTA_TRANSPORT_WAIT_ACK,
    COMPANION_U5_OTA_TRANSPORT_COMPLETE,
    COMPANION_U5_OTA_TRANSPORT_FAILED
} companion_u5_ota_transport_state_t;

typedef enum {
    COMPANION_U5_OTA_FRAME_DATA = 1,
    COMPANION_U5_OTA_FRAME_ACK = 2,
    COMPANION_U5_OTA_FRAME_NACK = 3,
    COMPANION_U5_OTA_FRAME_RATE = 4
} companion_u5_ota_frame_type_t;

typedef struct {
    companion_u5_ota_transport_state_t state;
    uint32_t sequence;
    uint32_t offset;
    uint32_t deadline_ms;
    uint32_t timeout_ms;
    uint8_t retries;
    uint32_t baud_rate;
    uint8_t pending_frame[16U + COMPANION_U5_OTA_TRANSPORT_MAX_PAYLOAD];
    uint16_t pending_bytes;
} companion_u5_ota_transport_t;

typedef struct {
    uint32_t sequence;
    uint32_t offset;
    const uint8_t *payload;
    uint16_t length;
    uint32_t payload_crc32;
} companion_u5_ota_data_frame_t;

typedef struct {
    uint8_t frame[16U + COMPANION_U5_OTA_TRANSPORT_MAX_PAYLOAD];
    uint16_t frame_bytes;
    uint16_t expected_bytes;
    uint32_t rejected_frames;
} companion_u5_ota_stream_decoder_t;

void companion_u5_ota_transport_init(companion_u5_ota_transport_t *transport);
bool companion_u5_ota_transport_begin_data(companion_u5_ota_transport_t *transport,
                                           uint32_t sequence, uint32_t offset,
                                           const uint8_t *payload, uint16_t length, uint32_t now_ms,
                                           uint32_t timeout_ms);
bool companion_u5_ota_transport_on_frame(companion_u5_ota_transport_t *transport,
                                         const uint8_t *frame, size_t frame_bytes, uint32_t now_ms);
bool companion_u5_ota_transport_poll_timeout(companion_u5_ota_transport_t *transport,
                                             uint32_t now_ms, uint32_t timeout_ms);
size_t companion_u5_ota_transport_pending_frame(const companion_u5_ota_transport_t *transport,
                                                const uint8_t **frame);
size_t
companion_u5_ota_transport_encode_control(uint8_t frame[COMPANION_U5_OTA_CONTROL_FRAME_BYTES],
                                          companion_u5_ota_frame_type_t type, uint32_t sequence);
bool companion_u5_ota_transport_decode_control(const uint8_t *frame, size_t frame_bytes,
                                               companion_u5_ota_frame_type_t *type,
                                               uint32_t *value);
bool companion_u5_ota_transport_decode_data(const uint8_t *frame, size_t frame_bytes,
                                            companion_u5_ota_data_frame_t *data_frame);
void companion_u5_ota_stream_decoder_init(companion_u5_ota_stream_decoder_t *decoder);
bool companion_u5_ota_stream_decoder_feed(companion_u5_ota_stream_decoder_t *decoder, uint8_t byte,
                                          companion_u5_ota_data_frame_t *data_frame);
void companion_u5_ota_stream_decoder_reset(companion_u5_ota_stream_decoder_t *decoder);

#endif
