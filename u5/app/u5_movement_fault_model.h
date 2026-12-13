#ifndef COMPANION_U5_MOVEMENT_FAULT_MODEL_H
#define COMPANION_U5_MOVEMENT_FAULT_MODEL_H

#include <stdbool.h>

typedef enum {
    COMPANION_U5_MOVEMENT_FAULT_NONE = 0,
    COMPANION_U5_MOVEMENT_FAULT_SENSOR,
    COMPANION_U5_MOVEMENT_FAULT_LINK,
    COMPANION_U5_MOVEMENT_FAULT_POWER,
    COMPANION_U5_MOVEMENT_FAULT_TIMEOUT,
    COMPANION_U5_MOVEMENT_FAULT_EMERGENCY_STOP
} companion_u5_movement_fault_t;

typedef struct {
    bool sensor_valid;
    bool link_valid;
    bool power_valid;
    bool high_load_allowed;
    bool command_timed_out;
    bool emergency_stop;
} companion_u5_movement_fault_input_t;

/* Priority is fail-closed: emergency, timeout, sensor, link, then power. */
companion_u5_movement_fault_t
companion_u5_movement_fault_evaluate(const companion_u5_movement_fault_input_t *input);

#endif
