#include "u5_ft6336.h"

#include <stddef.h>

#define FT6336_REGISTER_TOUCH_COUNT 0x02U
#define FT6336_REGISTER_TOUCH1_XH 0x03U
#define FT6336_TOUCH_COUNT_MASK 0x0FU
#define FT6336_TOUCH_EVENT_MASK 0xC0U
#define FT6336_TOUCH_EVENT_PRESS_DOWN 0x00U
#define FT6336_TOUCH_EVENT_CONTACT 0x80U
#define FT6336_COORD_HIGH_MASK 0x0FU
#define FT6336_RECOVERY_FAILURE_THRESHOLD 2U

static void note_failure(companion_u5_ft6336_t *device) {
    if (device != NULL && device->consecutive_failures < UINT8_MAX) {
        ++device->consecutive_failures;
    }
}

void companion_u5_ft6336_init(companion_u5_ft6336_t *device,
                              companion_u5_ft6336_read_fn read_registers, void *context) {
    if (device != NULL) {
        *device = (companion_u5_ft6336_t){.read_registers = read_registers, .context = context};
    }
}

void companion_u5_ft6336_set_recovery(companion_u5_ft6336_t *device,
                                      companion_u5_ft6336_recover_fn recover) {
    if (device != NULL) {
        device->recover = recover;
    }
}

bool companion_u5_ft6336_needs_recovery(const companion_u5_ft6336_t *device) {
    return device != NULL && device->recover != NULL &&
           device->consecutive_failures >= FT6336_RECOVERY_FAILURE_THRESHOLD;
}

bool companion_u5_ft6336_recover(companion_u5_ft6336_t *device) {
    if (!companion_u5_ft6336_needs_recovery(device) || !device->recover(device->context)) {
        return false;
    }
    device->consecutive_failures = 0U;
    return true;
}

void companion_u5_ft6336_note_valid_sample(companion_u5_ft6336_t *device) {
    if (device != NULL) {
        device->consecutive_failures = 0U;
    }
}

void companion_u5_ft6336_note_invalid_sample(companion_u5_ft6336_t *device) {
    note_failure(device);
}

void companion_u5_ft6336_note_deferred_read(companion_u5_ft6336_t *device) {
    if (device != NULL && device->consecutive_failures > 0U) {
        --device->consecutive_failures;
    }
}

void companion_u5_ft6336_note_bus_fault_handoff(companion_u5_ft6336_t *device) {
    if (device != NULL && device->consecutive_failures > 0U) {
        --device->consecutive_failures;
    }
}

companion_u5_touch_read_status_t companion_u5_ft6336_read(companion_u5_ft6336_t *device,
                                                          companion_u5_touch_sample_t *sample) {
    uint8_t registers[5];

    if (device == NULL || sample == NULL || device->read_registers == NULL) {
        return COMPANION_U5_TOUCH_READ_FAILED;
    }
    /* The count and first contact are contiguous. One transaction keeps the
     * sample coherent and halves the blocking I2C occupancy versus separate
     * count/coordinate reads. */
    if (!device->read_registers(device->context, FT6336_REGISTER_TOUCH_COUNT, registers,
                                sizeof(registers))) {
        note_failure(device);
        return COMPANION_U5_TOUCH_READ_FAILED;
    }
    *sample = (companion_u5_touch_sample_t){0};
    if ((registers[0] & FT6336_TOUCH_COUNT_MASK) == 0U) {
        return COMPANION_U5_TOUCH_READ_CURRENT;
    }
    const uint8_t event = registers[1] & FT6336_TOUCH_EVENT_MASK;
    if (event != FT6336_TOUCH_EVENT_PRESS_DOWN && event != FT6336_TOUCH_EVENT_CONTACT) {
        return COMPANION_U5_TOUCH_READ_CURRENT;
    }
    sample->pressed = true;
    sample->x =
        (uint16_t)(((uint16_t)(registers[1] & FT6336_COORD_HIGH_MASK) << 8U) | registers[2]);
    sample->y =
        (uint16_t)(((uint16_t)(registers[3] & FT6336_COORD_HIGH_MASK) << 8U) | registers[4]);
    return COMPANION_U5_TOUCH_READ_CURRENT;
}
