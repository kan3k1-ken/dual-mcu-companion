#ifndef COMPANION_U5_OTA_IMAGE_CONFIRMATION_H
#define COMPANION_U5_OTA_IMAGE_CONFIRMATION_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "u5_ota_partitions.h"

#define COMPANION_U5_OTA_TRAILER_MAGIC_BYTES 16U
#define COMPANION_U5_OTA_IMAGE_OK_OFFSET                                                           \
    ((COMPANION_U5_OTA_PRIMARY_BYTES - COMPANION_U5_OTA_TRAILER_MAGIC_BYTES -                      \
      COMPANION_U5_OTA_FLASH_PROGRAM_BYTES) &                                                      \
     ~(COMPANION_U5_OTA_FLASH_PROGRAM_BYTES - 1UL))
#define COMPANION_U5_OTA_IMAGE_OK_ADDRESS                                                          \
    (COMPANION_U5_OTA_PRIMARY_START + COMPANION_U5_OTA_IMAGE_OK_OFFSET)
#define COMPANION_U5_OTA_TRAILER_MAGIC_ADDRESS                                                     \
    (COMPANION_U5_OTA_PRIMARY_START + COMPANION_U5_OTA_PRIMARY_BYTES -                             \
     COMPANION_U5_OTA_TRAILER_MAGIC_BYTES)

typedef bool (*companion_u5_ota_flash_read_fn)(void *context, uint32_t address, void *data,
                                               size_t size);
typedef bool (*companion_u5_ota_flash_program_fn)(void *context, uint32_t address, const void *data,
                                                  size_t size);

typedef struct {
    companion_u5_ota_flash_read_fn read;
    companion_u5_ota_flash_program_fn program;
    void *context;
    bool primary_build_enabled;
} companion_u5_ota_image_confirmation_t;

typedef enum {
    COMPANION_U5_OTA_IMAGE_STATE_INVALID = 0,
    COMPANION_U5_OTA_IMAGE_STATE_NOT_CANDIDATE,
    COMPANION_U5_OTA_IMAGE_STATE_CANDIDATE,
    COMPANION_U5_OTA_IMAGE_STATE_CONFIRMED,
} companion_u5_ota_image_state_t;

bool companion_u5_ota_image_confirmation_state(
    const companion_u5_ota_image_confirmation_t *confirmation,
    companion_u5_ota_image_state_t *state);
bool companion_u5_ota_image_confirm(void *context);

_Static_assert(COMPANION_U5_OTA_IMAGE_OK_OFFSET == 0x000CFFE0UL,
               "MCUboot Primary image-ok offset changed");
_Static_assert(COMPANION_U5_OTA_IMAGE_OK_ADDRESS == 0x080EFFE0UL,
               "MCUboot Primary image-ok address changed");

#endif
