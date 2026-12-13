#include "u5_power_adc_adapter.h"

#include <stddef.h>

#define COMPANION_U5_POWER_MAX_MONOTONIC_INTERVAL_MS 0x80000000U

static bool valid_sample(const companion_u5_power_input_t *sample, uint32_t now_ms) {
    if (sample == NULL || !sample->sample_valid ||
        sample->battery_per_mille > COMPANION_U5_POWER_BATTERY_SCALE ||
        sample->rail_maximum_sample_age_ms == 0U ||
        sample->rail_maximum_sample_age_ms >= COMPANION_U5_POWER_MAX_MONOTONIC_INTERVAL_MS ||
        (uint32_t)(now_ms - sample->rail_sampled_at_ms) > sample->rail_maximum_sample_age_ms) {
        return false;
    }
    /* Servo output is fail-closed until a calibrated rail measurement exists. */
    return sample->rail_voltage_valid && sample->rail_voltage_calibrated &&
           !sample->rail_voltage_saturated && !sample->rail_voltage_drifted &&
           sample->rail_voltage_mv != 0U;
}

bool companion_u5_power_adc_adapter_init(companion_u5_power_adc_adapter_t *adapter,
                                         companion_u5_power_adc_read_fn read, void *context) {
    if (adapter == NULL || read == NULL) {
        return false;
    }
    *adapter = (companion_u5_power_adc_adapter_t){.read = read, .context = context};
    return true;
}

bool companion_u5_power_adc_adapter_read(const companion_u5_power_adc_adapter_t *adapter,
                                         uint32_t now_ms, companion_u5_power_input_t *sample) {
    companion_u5_power_input_t candidate = {0};

    if (sample == NULL) {
        return false;
    }
    *sample = (companion_u5_power_input_t){0};
    if (adapter == NULL || adapter->read == NULL ||
        !adapter->read(adapter->context, now_ms, &candidate) || !valid_sample(&candidate, now_ms)) {
        return false;
    }
    candidate.rail_sample_fresh = true;
    *sample = candidate;
    return true;
}
