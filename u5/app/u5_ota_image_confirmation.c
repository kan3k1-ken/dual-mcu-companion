#include "u5_ota_image_confirmation.h"

#include <string.h>

static const uint8_t g_mcuboot_magic[COMPANION_U5_OTA_TRAILER_MAGIC_BYTES] = {
    0x10U, 0x00U, 0x2dU, 0xe1U, 0x5dU, 0x29U, 0x41U, 0x0bU,
    0x8dU, 0x77U, 0x67U, 0x9cU, 0x11U, 0x0fU, 0x1fU, 0x8aU,
};

static bool is_erased(const uint8_t *data, size_t size) {
    size_t index;
    for (index = 0U; index < size; ++index) {
        if (data[index] != UINT8_C(0xff)) {
            return false;
        }
    }
    return true;
}

static bool is_image_ok(const uint8_t *data) {
    return data[0] == UINT8_C(1) && is_erased(&data[1], COMPANION_U5_OTA_FLASH_PROGRAM_BYTES - 1U);
}

bool companion_u5_ota_image_confirmation_state(
    const companion_u5_ota_image_confirmation_t *confirmation,
    companion_u5_ota_image_state_t *state) {
    uint8_t magic[COMPANION_U5_OTA_TRAILER_MAGIC_BYTES];
    _Alignas(COMPANION_U5_OTA_FLASH_PROGRAM_BYTES)
        uint8_t image_ok[COMPANION_U5_OTA_FLASH_PROGRAM_BYTES];

    if (confirmation == NULL || state == NULL || !confirmation->primary_build_enabled ||
        confirmation->read == NULL || confirmation->program == NULL) {
        return false;
    }
    *state = COMPANION_U5_OTA_IMAGE_STATE_INVALID;
    if (!confirmation->read(confirmation->context, COMPANION_U5_OTA_TRAILER_MAGIC_ADDRESS, magic,
                            sizeof(magic)) ||
        !confirmation->read(confirmation->context, COMPANION_U5_OTA_IMAGE_OK_ADDRESS, image_ok,
                            sizeof(image_ok))) {
        return false;
    }
    if (is_erased(magic, sizeof(magic))) {
        *state = COMPANION_U5_OTA_IMAGE_STATE_NOT_CANDIDATE;
    } else if (memcmp(magic, g_mcuboot_magic, sizeof(magic)) != 0) {
        *state = COMPANION_U5_OTA_IMAGE_STATE_INVALID;
    } else if (is_erased(image_ok, sizeof(image_ok))) {
        *state = COMPANION_U5_OTA_IMAGE_STATE_CANDIDATE;
    } else if (is_image_ok(image_ok)) {
        *state = COMPANION_U5_OTA_IMAGE_STATE_CONFIRMED;
    } else {
        *state = COMPANION_U5_OTA_IMAGE_STATE_INVALID;
    }
    return true;
}

bool companion_u5_ota_image_confirm(void *context) {
    companion_u5_ota_image_confirmation_t *confirmation = context;
    companion_u5_ota_image_state_t state;
    _Alignas(COMPANION_U5_OTA_FLASH_PROGRAM_BYTES)
        uint8_t image_ok[COMPANION_U5_OTA_FLASH_PROGRAM_BYTES];

    if (!companion_u5_ota_image_confirmation_state(confirmation, &state)) {
        return false;
    }
    if (state == COMPANION_U5_OTA_IMAGE_STATE_CONFIRMED) {
        return true;
    }
    if (state != COMPANION_U5_OTA_IMAGE_STATE_CANDIDATE) {
        return false;
    }
    memset(image_ok, UINT8_C(0xff), sizeof(image_ok));
    image_ok[0] = UINT8_C(1);
    if (!confirmation->program(confirmation->context, COMPANION_U5_OTA_IMAGE_OK_ADDRESS, image_ok,
                               sizeof(image_ok))) {
        return false;
    }
    memset(image_ok, 0, sizeof(image_ok));
    return confirmation->read(confirmation->context, COMPANION_U5_OTA_IMAGE_OK_ADDRESS, image_ok,
                              sizeof(image_ok)) &&
           is_image_ok(image_ok);
}
