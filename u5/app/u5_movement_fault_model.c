#include "u5_movement_fault_model.h"

#include <stddef.h>

companion_u5_movement_fault_t
companion_u5_movement_fault_evaluate(const companion_u5_movement_fault_input_t *input) {
    if (input == NULL)
        return COMPANION_U5_MOVEMENT_FAULT_SENSOR;
    if (input->emergency_stop)
        return COMPANION_U5_MOVEMENT_FAULT_EMERGENCY_STOP;
    if (input->command_timed_out)
        return COMPANION_U5_MOVEMENT_FAULT_TIMEOUT;
    if (!input->sensor_valid)
        return COMPANION_U5_MOVEMENT_FAULT_SENSOR;
    if (!input->link_valid)
        return COMPANION_U5_MOVEMENT_FAULT_LINK;
    if (!input->power_valid || !input->high_load_allowed)
        return COMPANION_U5_MOVEMENT_FAULT_POWER;
    return COMPANION_U5_MOVEMENT_FAULT_NONE;
}
