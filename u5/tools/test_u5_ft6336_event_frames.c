#include "u5_ft6336.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    uint8_t registers[7];
} fake_bus_t;

static bool fake_read(void *context, uint8_t address, uint8_t *bytes, uint32_t byte_count) {
    fake_bus_t *bus = context;

    if (bus == NULL || bytes == NULL || (uint32_t)address + byte_count > sizeof(bus->registers)) {
        return false;
    }
    (void)memcpy(bytes, &bus->registers[address], byte_count);
    return true;
}

static bool defer_read(void *context, uint8_t address, uint8_t *bytes, uint32_t byte_count) {
    (void)context;
    (void)address;
    (void)bytes;
    (void)byte_count;
    return false;
}

static bool check_event(uint8_t event_bits, uint16_t x, uint16_t y, bool expected_pressed) {
    fake_bus_t bus = {
        .registers =
            {
                [2] = 1U,
                [3] = (uint8_t)(event_bits | ((x >> 8U) & 0x0FU)),
                [4] = (uint8_t)x,
                [5] = (uint8_t)((y >> 8U) & 0x0FU),
                [6] = (uint8_t)y,
            },
    };
    companion_u5_ft6336_t device;
    companion_u5_touch_sample_t sample = {
        .pressed = !expected_pressed, .x = UINT16_MAX, .y = UINT16_MAX};

    companion_u5_ft6336_init(&device, fake_read, &bus);
    if (companion_u5_ft6336_read(&device, &sample) != COMPANION_U5_TOUCH_READ_CURRENT ||
        sample.pressed != expected_pressed) {
        return false;
    }
    if (expected_pressed) {
        return sample.x == x && sample.y == y;
    }
    return sample.x == 0U && sample.y == 0U;
}

int main(void) {
    companion_u5_ft6336_t deferred_device;
    companion_u5_touch_sample_t deferred_sample = {0};

    if (!check_event(0x00U, 0U, 0U, true)) {
        fputs("FAIL: press-down at the valid (0,0) edge must remain pressed\n", stderr);
        return 1;
    }
    if (!check_event(0x80U, 0x123U, 0x0ABU, true)) {
        fputs("FAIL: contact event must remain pressed and preserve coordinates\n", stderr);
        return 1;
    }
    if (!check_event(0x40U, 0U, 0U, false)) {
        fputs("FAIL: lift-up event must decode as release\n", stderr);
        return 1;
    }
    if (!check_event(0xC0U, 0U, 0U, false)) {
        fputs("FAIL: no-event frame must decode as release\n", stderr);
        return 1;
    }
    companion_u5_ft6336_init(&deferred_device, defer_read, NULL);
    for (uint32_t attempt = 0U; attempt < 2U; ++attempt) {
        if (companion_u5_ft6336_read(&deferred_device, &deferred_sample) !=
            COMPANION_U5_TOUCH_READ_FAILED) {
            fputs("FAIL: deferred ownership must retain the public failed-read ABI\n", stderr);
            return 1;
        }
        companion_u5_ft6336_note_deferred_read(&deferred_device);
    }
    if (deferred_device.consecutive_failures != 0U ||
        companion_u5_ft6336_needs_recovery(&deferred_device)) {
        fputs("FAIL: deferred I2C1 ownership must not advance FT6336 recovery\n", stderr);
        return 1;
    }
    companion_u5_ft6336_note_bus_fault_handoff(&deferred_device);
    if (deferred_device.consecutive_failures != 0U) {
        fputs("FAIL: bus-fault handoff must not underflow the failure counter\n", stderr);
        return 1;
    }
    if (companion_u5_ft6336_read(&deferred_device, &deferred_sample) !=
            COMPANION_U5_TOUCH_READ_FAILED ||
        companion_u5_ft6336_read(&deferred_device, &deferred_sample) !=
            COMPANION_U5_TOUCH_READ_FAILED) {
        fputs("FAIL: transport failures must retain the public failed-read ABI\n", stderr);
        return 1;
    }
    if (deferred_device.consecutive_failures != 2U) {
        fputs("FAIL: two transport failures must remain observable before handoff\n", stderr);
        return 1;
    }
    companion_u5_ft6336_note_bus_fault_handoff(&deferred_device);
    if (deferred_device.consecutive_failures != 1U ||
        companion_u5_ft6336_needs_recovery(&deferred_device)) {
        fputs("FAIL: bus-fault handoff must roll back only the current failure\n", stderr);
        return 1;
    }
    puts("PASS: FT6336 event flags distinguish active contact from lift-up and no-event frames");
    return 0;
}
