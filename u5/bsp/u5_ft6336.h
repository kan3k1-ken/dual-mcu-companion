#ifndef COMPANION_U5_FT6336_H
#define COMPANION_U5_FT6336_H

#include "u5_touch_port.h"

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef bool (*companion_u5_ft6336_read_fn)(void *context, uint8_t register_address, uint8_t *bytes,
                                            uint32_t byte_count);
typedef bool (*companion_u5_ft6336_recover_fn)(void *context);

typedef struct {
    companion_u5_ft6336_read_fn read_registers;
    companion_u5_ft6336_recover_fn recover;
    void *context;
    uint8_t consecutive_failures;
} companion_u5_ft6336_t;

void companion_u5_ft6336_init(companion_u5_ft6336_t *device,
                              companion_u5_ft6336_read_fn read_registers, void *context);
void companion_u5_ft6336_set_recovery(companion_u5_ft6336_t *device,
                                      companion_u5_ft6336_recover_fn recover);
bool companion_u5_ft6336_needs_recovery(const companion_u5_ft6336_t *device);
bool companion_u5_ft6336_recover(companion_u5_ft6336_t *device);
void companion_u5_ft6336_note_valid_sample(companion_u5_ft6336_t *device);
void companion_u5_ft6336_note_invalid_sample(companion_u5_ft6336_t *device);
void companion_u5_ft6336_note_deferred_read(companion_u5_ft6336_t *device);
void companion_u5_ft6336_note_bus_fault_handoff(companion_u5_ft6336_t *device);
companion_u5_touch_read_status_t companion_u5_ft6336_read(companion_u5_ft6336_t *device,
                                                          companion_u5_touch_sample_t *sample);

#ifdef __cplusplus
}
#endif

#endif
