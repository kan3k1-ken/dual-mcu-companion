#include "u5_cota_image_transfer.h"

#include <stdio.h>
#include <string.h>

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #condition);                           \
            return 1;                                                                              \
        }                                                                                          \
    } while (0)

static void put16(uint8_t *bytes, uint16_t value) {
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8U);
}

static void put32(uint8_t *bytes, uint32_t value) {
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8U);
    bytes[2] = (uint8_t)(value >> 16U);
    bytes[3] = (uint8_t)(value >> 24U);
}

static void fill(uint8_t *bytes, size_t length, uint8_t seed) {
    for (size_t index = 0U; index < length; ++index) {
        bytes[index] = (uint8_t)(seed + index);
    }
}

int main(void) {
    uint8_t identity[112] = {0};
    uint8_t write_wire[512] = {0};
    uint8_t response[48];
    uint8_t error[2] = {0};
    companion_u5_cota_image_request_t request;
    companion_u5_cota_image_write_t write;
    companion_u5_cota_image_identity_t trial;

    memcpy(identity, "CIB1", 4U);
    identity[4] = 1U;
    identity[5] = 1U;
    put32(identity + 8U, 1000U);
    put32(identity + 12U, 9U);
    fill(identity + 16U, 32U, 0x10U);
    fill(identity + 48U, 32U, 0x40U);
    fill(identity + 80U, 32U, 0x70U);
    CHECK(companion_u5_cota_image_request_decode(identity, sizeof(identity), "CIB1", &request));
    CHECK(request.action == COMPANION_U5_COTA_IMAGE_ACTION_START);
    CHECK(request.identity.image_bytes == 1000U && request.identity.security_counter == 9U);
    identity[4] = 2U;
    CHECK(companion_u5_cota_image_request_decode(identity, sizeof(identity), "CIB1", &request));
    identity[6] = 1U;
    CHECK(!companion_u5_cota_image_request_decode(identity, sizeof(identity), "CIB1", &request));
    identity[6] = 0U;
    memcpy(identity, "CIT1", 4U);
    identity[4] = 1U;
    CHECK(companion_u5_cota_image_trial_decode(identity, sizeof(identity), &trial));
    identity[4] = 2U;
    CHECK(!companion_u5_cota_image_trial_decode(identity, sizeof(identity), &trial));

    memcpy(write_wire, "CIW1", 4U);
    put32(write_wire + 4U, 0U);
    put16(write_wire + 8U, 496U);
    put32(write_wire + 12U, 1000U);
    fill(write_wire + 16U, 496U, 0xa0U);
    CHECK(companion_u5_cota_image_write_decode(write_wire, sizeof(write_wire), &write));
    CHECK(write.offset == 0U && write.data_bytes == 496U && write.image_bytes == 1000U);
    put32(write_wire + 4U, 496U);
    put16(write_wire + 8U, 8U);
    CHECK(!companion_u5_cota_image_write_decode(write_wire, 24U, &write));
    put32(write_wire + 4U, 992U);
    CHECK(companion_u5_cota_image_write_decode(write_wire, 24U, &write));

    CHECK(companion_u5_cota_image_response_encode("CBR1", 1U, 1U, 0U, 1000U, 0U, identity + 80U,
                                                  response));
    CHECK(memcmp(response, "CBR1", 4U) == 0 && response[4] == 1U && response[5] == 1U);
    companion_u5_cota_image_error_encode(COMPANION_U5_COTA_IMAGE_ERROR_DURABILITY, error);
    CHECK(error[0] == 11U && error[1] == 0U);

    puts("U5 COTA image transfer: identity, chunk and response codec PASS");
    return 0;
}
