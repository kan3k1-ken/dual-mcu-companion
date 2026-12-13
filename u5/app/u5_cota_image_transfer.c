#include "u5_cota_image_transfer.h"

#include "u5_ota_partitions.h"

#include <string.h>

static uint16_t read_le16(const uint8_t *bytes) {
    return (uint16_t)bytes[0] | ((uint16_t)bytes[1] << 8U);
}

static uint32_t read_le32(const uint8_t *bytes) {
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8U) | ((uint32_t)bytes[2] << 16U) |
           ((uint32_t)bytes[3] << 24U);
}

static void write_le32(uint8_t *bytes, uint32_t value) {
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8U);
    bytes[2] = (uint8_t)(value >> 16U);
    bytes[3] = (uint8_t)(value >> 24U);
}

static bool nonzero(const uint8_t *bytes, size_t length) {
    uint8_t value = 0U;
    if (bytes == NULL) {
        return false;
    }
    for (size_t index = 0U; index < length; ++index) {
        value |= bytes[index];
    }
    return value != 0U;
}

static bool identity_valid(const companion_u5_cota_image_identity_t *identity) {
    return identity != NULL && identity->image_bytes != 0U &&
           identity->image_bytes <= COMPANION_U5_OTA_SECONDARY_BYTES &&
           identity->security_counter != 0U &&
           nonzero(identity->manifest_sha256, sizeof(identity->manifest_sha256)) &&
           nonzero(identity->admission_sha256, sizeof(identity->admission_sha256)) &&
           nonzero(identity->image_sha256, sizeof(identity->image_sha256));
}

bool companion_u5_cota_image_identity_equal(const companion_u5_cota_image_identity_t *left,
                                            const companion_u5_cota_image_identity_t *right) {
    return left != NULL && right != NULL && left->image_bytes == right->image_bytes &&
           left->security_counter == right->security_counter &&
           memcmp(left->manifest_sha256, right->manifest_sha256, 32U) == 0 &&
           memcmp(left->admission_sha256, right->admission_sha256, 32U) == 0 &&
           memcmp(left->image_sha256, right->image_sha256, 32U) == 0;
}

static bool decode_identity(const uint8_t *payload, size_t length, const char marker[4],
                            uint8_t expected_action, bool allow_status,
                            companion_u5_cota_image_request_t *request) {
    if (payload == NULL || marker == NULL || request == NULL ||
        length != COMPANION_U5_COTA_IMAGE_IDENTITY_BYTES || memcmp(payload, marker, 4U) != 0 ||
        payload[5] != 1U || payload[6] != 0U || payload[7] != 0U ||
        (payload[4] != expected_action &&
         (!allow_status || payload[4] != COMPANION_U5_COTA_IMAGE_ACTION_STATUS))) {
        return false;
    }
    memset(request, 0, sizeof(*request));
    request->action = (companion_u5_cota_image_action_t)payload[4];
    request->identity.image_bytes = read_le32(payload + 8U);
    request->identity.security_counter = read_le32(payload + 12U);
    memcpy(request->identity.manifest_sha256, payload + 16U, 32U);
    memcpy(request->identity.admission_sha256, payload + 48U, 32U);
    memcpy(request->identity.image_sha256, payload + 80U, 32U);
    if (!identity_valid(&request->identity)) {
        memset(request, 0, sizeof(*request));
        return false;
    }
    return true;
}

bool companion_u5_cota_image_request_decode(const uint8_t *payload, size_t length,
                                            const char marker[4],
                                            companion_u5_cota_image_request_t *request) {
    return decode_identity(payload, length, marker, COMPANION_U5_COTA_IMAGE_ACTION_START, true,
                           request);
}

bool companion_u5_cota_image_trial_decode(const uint8_t *payload, size_t length,
                                          companion_u5_cota_image_identity_t *identity) {
    companion_u5_cota_image_request_t request;
    if (identity == NULL ||
        !decode_identity(payload, length, "CIT1", COMPANION_U5_COTA_IMAGE_ACTION_START, false,
                         &request)) {
        return false;
    }
    *identity = request.identity;
    return true;
}

bool companion_u5_cota_image_write_decode(const uint8_t *payload, size_t length,
                                          companion_u5_cota_image_write_t *write) {
    uint16_t data_bytes;
    uint32_t offset;
    uint32_t image_bytes;
    if (payload == NULL || write == NULL || length < COMPANION_U5_COTA_IMAGE_WRITE_HEADER_BYTES ||
        length >
            COMPANION_U5_COTA_IMAGE_WRITE_HEADER_BYTES + COMPANION_U5_COTA_IMAGE_WRITE_MAX_BYTES ||
        memcmp(payload, "CIW1", 4U) != 0 || payload[10] != 0U || payload[11] != 0U) {
        return false;
    }
    offset = read_le32(payload + 4U);
    data_bytes = read_le16(payload + 8U);
    image_bytes = read_le32(payload + 12U);
    if (data_bytes == 0U || data_bytes > COMPANION_U5_COTA_IMAGE_WRITE_MAX_BYTES ||
        length != COMPANION_U5_COTA_IMAGE_WRITE_HEADER_BYTES + data_bytes || image_bytes == 0U ||
        image_bytes > COMPANION_U5_OTA_SECONDARY_BYTES || offset >= image_bytes ||
        data_bytes > image_bytes - offset || offset % COMPANION_U5_OTA_FLASH_PROGRAM_BYTES != 0U ||
        (data_bytes != image_bytes - offset &&
         data_bytes % COMPANION_U5_OTA_FLASH_PROGRAM_BYTES != 0U)) {
        return false;
    }
    memset(write, 0, sizeof(*write));
    write->offset = offset;
    write->data_bytes = data_bytes;
    write->image_bytes = image_bytes;
    memcpy(write->data, payload + COMPANION_U5_COTA_IMAGE_WRITE_HEADER_BYTES, data_bytes);
    return true;
}

bool companion_u5_cota_image_response_encode(const char marker[4], uint8_t action, uint8_t state,
                                             uint8_t flags, uint32_t image_bytes,
                                             uint32_t committed_bytes,
                                             const uint8_t image_sha256[32], uint8_t output[48]) {
    if (marker == NULL || image_sha256 == NULL || output == NULL || action == 0U || state == 0U ||
        image_bytes == 0U || image_bytes > COMPANION_U5_OTA_SECONDARY_BYTES ||
        committed_bytes > image_bytes || !nonzero(image_sha256, 32U)) {
        return false;
    }
    memset(output, 0, COMPANION_U5_COTA_IMAGE_RESPONSE_BYTES);
    memcpy(output, marker, 4U);
    output[4] = action;
    output[5] = state;
    output[6] = flags;
    write_le32(output + 8U, image_bytes);
    write_le32(output + 12U, committed_bytes);
    memcpy(output + 16U, image_sha256, 32U);
    return true;
}

bool companion_u5_cota_image_write_response_encode(uint8_t state, uint8_t flags,
                                                   uint32_t image_bytes, uint32_t committed_bytes,
                                                   const uint8_t image_sha256[32],
                                                   uint8_t output[48]) {
    if (!companion_u5_cota_image_response_encode("CWR1", state, 1U, 0U, image_bytes,
                                                 committed_bytes, image_sha256, output)) {
        return false;
    }
    output[4] = state;
    output[5] = flags;
    output[6] = 0U;
    return true;
}

bool companion_u5_cota_image_trial_response_encode(uint32_t image_bytes,
                                                   const uint8_t image_sha256[32],
                                                   uint8_t output[48]) {
    if (!companion_u5_cota_image_response_encode("CTR1", 1U, 1U, 0U, image_bytes, image_bytes,
                                                 image_sha256, output)) {
        return false;
    }
    output[4] = 1U;
    output[5] = 1U;
    output[6] = 3U;
    return true;
}

void companion_u5_cota_image_error_encode(companion_u5_cota_image_error_t error,
                                          uint8_t output[2]) {
    if (output == NULL) {
        return;
    }
    output[0] = (uint8_t)error;
    output[1] = 0U;
}
