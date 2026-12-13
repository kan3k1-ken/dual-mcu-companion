#include "u5_ota_protocol.h"

uint32_t companion_u5_ota_crc32(const uint8_t *data, size_t length) {
    uint32_t crc = 0xFFFFFFFFUL;
    size_t i;
    uint8_t bit;
    if ((data == NULL) && (length != 0U))
        return 0U;
    for (i = 0U; i < length; ++i) {
        crc ^= data[i];
        for (bit = 0U; bit < 8U; ++bit) {
            crc = (crc & 1U) != 0U ? (crc >> 1U) ^ 0xEDB88320UL : (crc >> 1U);
        }
    }
    return crc ^ 0xFFFFFFFFUL;
}

static uint32_t crc32_update(uint32_t crc, const uint8_t *data, size_t length) {
    size_t i;
    uint8_t bit;
    for (i = 0U; i < length; ++i) {
        crc ^= data[i];
        for (bit = 0U; bit < 8U; ++bit) {
            crc = (crc & 1U) != 0U ? (crc >> 1U) ^ 0xEDB88320UL : (crc >> 1U);
        }
    }
    return crc;
}

bool companion_u5_ota_begin(companion_u5_ota_receiver_t *receiver,
                            const companion_u5_ota_manifest_t *manifest, uint32_t expected_board_id,
                            uint32_t rollback_floor) {
    if (receiver == NULL || manifest == NULL || manifest->magic != COMPANION_U5_OTA_MAGIC ||
        manifest->format_version != 1U || manifest->header_bytes < sizeof(*manifest) ||
        manifest->board_id != expected_board_id || manifest->image_bytes == 0U ||
        manifest->image_bytes > COMPANION_U5_OTA_MAX_IMAGE_BYTES ||
        manifest->image_version < rollback_floor) {
        return false;
    }
    *receiver = (companion_u5_ota_receiver_t){.manifest = *manifest,
                                              .rollback_floor = rollback_floor,
                                              .received_bytes = 0U,
                                              .next_sequence = 0U,
                                              .image_crc32 = 0xFFFFFFFFUL,
                                              .active = true,
                                              .complete = false};
    return true;
}

bool companion_u5_ota_accept_chunk(companion_u5_ota_receiver_t *receiver, uint32_t sequence,
                                   uint32_t absolute_offset, const uint8_t *data, uint16_t length,
                                   uint32_t chunk_crc32) {
    if (receiver == NULL || !receiver->active || receiver->complete || data == NULL ||
        length == 0U || length > COMPANION_U5_OTA_MAX_CHUNK_BYTES ||
        sequence != receiver->next_sequence || receiver->next_sequence == UINT32_MAX ||
        absolute_offset != receiver->received_bytes ||
        absolute_offset > receiver->manifest.image_bytes ||
        (uint32_t)length > receiver->manifest.image_bytes - absolute_offset ||
        companion_u5_ota_crc32(data, length) != chunk_crc32) {
        return false;
    }
    receiver->image_crc32 = crc32_update(receiver->image_crc32, data, length);
    receiver->received_bytes += length;
    receiver->next_sequence++;
    return true;
}

bool companion_u5_ota_finish(companion_u5_ota_receiver_t *receiver, uint32_t image_crc32) {
    if (receiver == NULL || !receiver->active || receiver->complete ||
        receiver->received_bytes != receiver->manifest.image_bytes ||
        image_crc32 != receiver->manifest.image_crc32 ||
        (receiver->image_crc32 ^ 0xFFFFFFFFUL) != receiver->manifest.image_crc32) {
        return false;
    }
    receiver->complete = true;
    receiver->active = false;
    return true;
}
