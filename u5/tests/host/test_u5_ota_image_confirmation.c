#include "u5_ota_image_confirmation.h"

#include <stdio.h>
#include <string.h>

typedef struct {
    uint8_t image_ok[COMPANION_U5_OTA_FLASH_PROGRAM_BYTES];
    uint8_t magic[COMPANION_U5_OTA_TRAILER_MAGIC_BYTES];
    unsigned reads;
    unsigned writes;
    bool read_result;
    bool write_result;
    bool corrupt_readback;
    uint32_t write_address;
    size_t write_size;
} fake_flash_t;

static const uint8_t g_magic[COMPANION_U5_OTA_TRAILER_MAGIC_BYTES] = {
    0x10U, 0x00U, 0x2dU, 0xe1U, 0x5dU, 0x29U, 0x41U, 0x0bU,
    0x8dU, 0x77U, 0x67U, 0x9cU, 0x11U, 0x0fU, 0x1fU, 0x8aU,
};

static bool read_flash(void *context, uint32_t address, void *data, size_t size) {
    fake_flash_t *fake = context;
    fake->reads++;
    if (!fake->read_result) {
        return false;
    }
    if (address == COMPANION_U5_OTA_IMAGE_OK_ADDRESS && size == sizeof(fake->image_ok)) {
        memcpy(data, fake->image_ok, size);
        if (fake->corrupt_readback && fake->writes != 0U) {
            ((uint8_t *)data)[0] = 0U;
        }
        return true;
    }
    if (address == COMPANION_U5_OTA_TRAILER_MAGIC_ADDRESS && size == sizeof(fake->magic)) {
        memcpy(data, fake->magic, size);
        return true;
    }
    return false;
}

static bool program_flash(void *context, uint32_t address, const void *data, size_t size) {
    fake_flash_t *fake = context;
    fake->writes++;
    fake->write_address = address;
    fake->write_size = size;
    if (!fake->write_result || address != COMPANION_U5_OTA_IMAGE_OK_ADDRESS ||
        size != sizeof(fake->image_ok)) {
        return false;
    }
    memcpy(fake->image_ok, data, size);
    return true;
}

static void init_fake(fake_flash_t *fake) {
    memset(fake, 0, sizeof(*fake));
    memset(fake->image_ok, 0xff, sizeof(fake->image_ok));
    memcpy(fake->magic, g_magic, sizeof(fake->magic));
    fake->read_result = true;
    fake->write_result = true;
}

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #condition);                           \
            return 1;                                                                              \
        }                                                                                          \
    } while (0)

int main(void) {
    fake_flash_t fake;
    companion_u5_ota_image_state_t state;
    companion_u5_ota_image_confirmation_t confirmation = {
        .read = read_flash, .program = program_flash, .primary_build_enabled = true};

    init_fake(&fake);
    confirmation.context = &fake;
    CHECK(COMPANION_U5_OTA_IMAGE_OK_OFFSET == 0x000CFFE0UL);
    CHECK(COMPANION_U5_OTA_IMAGE_OK_ADDRESS == 0x080EFFE0UL);
    CHECK(companion_u5_ota_image_confirmation_state(&confirmation, &state));
    CHECK(state == COMPANION_U5_OTA_IMAGE_STATE_CANDIDATE);
    CHECK(companion_u5_ota_image_confirm(&confirmation));
    CHECK(fake.writes == 1U && fake.write_address == COMPANION_U5_OTA_IMAGE_OK_ADDRESS);
    CHECK(fake.write_size == COMPANION_U5_OTA_FLASH_PROGRAM_BYTES);
    CHECK(fake.image_ok[0] == 1U && fake.image_ok[1] == 0xffU);
    CHECK(companion_u5_ota_image_confirm(&confirmation));
    CHECK(fake.writes == 1U);

    init_fake(&fake);
    fake.image_ok[0] = 2U;
    CHECK(companion_u5_ota_image_confirmation_state(&confirmation, &state));
    CHECK(state == COMPANION_U5_OTA_IMAGE_STATE_INVALID);
    CHECK(!companion_u5_ota_image_confirm(&confirmation) && fake.writes == 0U);

    init_fake(&fake);
    fake.magic[3] ^= 1U;
    CHECK(companion_u5_ota_image_confirmation_state(&confirmation, &state));
    CHECK(state == COMPANION_U5_OTA_IMAGE_STATE_INVALID);
    CHECK(!companion_u5_ota_image_confirm(&confirmation));

    init_fake(&fake);
    memset(fake.magic, 0xff, sizeof(fake.magic));
    CHECK(companion_u5_ota_image_confirmation_state(&confirmation, &state));
    CHECK(state == COMPANION_U5_OTA_IMAGE_STATE_NOT_CANDIDATE);
    CHECK(!companion_u5_ota_image_confirm(&confirmation));

    init_fake(&fake);
    fake.read_result = false;
    CHECK(!companion_u5_ota_image_confirmation_state(&confirmation, &state));
    CHECK(!companion_u5_ota_image_confirm(&confirmation));

    init_fake(&fake);
    fake.write_result = false;
    CHECK(!companion_u5_ota_image_confirm(&confirmation) && fake.writes == 1U);
    init_fake(&fake);
    fake.corrupt_readback = true;
    CHECK(!companion_u5_ota_image_confirm(&confirmation) && fake.writes == 1U);

    init_fake(&fake);
    confirmation.primary_build_enabled = false;
    CHECK(!companion_u5_ota_image_confirmation_state(&confirmation, &state));
    CHECK(!companion_u5_ota_image_confirm(&confirmation) && fake.writes == 0U);
    puts("U5 OTA image confirmation: PASS");
    return 0;
}
