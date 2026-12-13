#ifndef COMPANION_U5_POWER_ADC_ADAPTER_H
#define COMPANION_U5_POWER_ADC_ADAPTER_H

#include "power_policy.h"

#include <stdbool.h>
#include <stdint.h>

/* Board code owns ADC handles, channels, divider ratios and calibration. It
 * returns engineering units so this boundary never encodes an unverified
 * CubeMX or schematic assumption. */
typedef bool (*companion_u5_power_adc_read_fn)(void *context, uint32_t now_ms,
                                               companion_u5_power_input_t *sample);

typedef struct {
    companion_u5_power_adc_read_fn read;
    void *context;
} companion_u5_power_adc_adapter_t;

bool companion_u5_power_adc_adapter_init(companion_u5_power_adc_adapter_t *adapter,
                                         companion_u5_power_adc_read_fn read, void *context);

/* Returns one complete validated sample, or clears output and returns false. */
bool companion_u5_power_adc_adapter_read(const companion_u5_power_adc_adapter_t *adapter,
                                         uint32_t now_ms, companion_u5_power_input_t *sample);

#endif
