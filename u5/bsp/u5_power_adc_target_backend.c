#include "u5_power_adc_target_backend.h"

#include <stddef.h>

static bool valid_config(const companion_u5_power_adc_target_config_t *c) {
    return c != NULL && c->adc_full_scale != 0U && c->adc_reference_mv != 0U &&
           c->adc_full_scale <= UINT16_MAX && c->current_zero_raw <= c->adc_full_scale &&
           c->voltage_divider_numerator != 0U && c->voltage_divider_denominator != 0U &&
           c->current_ma_per_mv != 0U && c->maximum_sample_age_ms != 0U;
}

bool companion_u5_power_adc_target_init(companion_u5_power_adc_target_backend_t *backend,
                                        companion_u5_power_adc_raw_read_fn read_raw, void *context,
                                        const companion_u5_power_adc_target_config_t *config) {
    if (backend == NULL || read_raw == NULL || !valid_config(config) ||
        config->voltage_divider_numerator < config->voltage_divider_denominator) {
        return false;
    }
    *backend = (companion_u5_power_adc_target_backend_t){
        .read_raw = read_raw, .context = context, .config = *config};
    return true;
}

bool companion_u5_power_adc_target_read(const companion_u5_power_adc_target_backend_t *backend,
                                        uint32_t now_ms, companion_u5_power_input_t *sample) {
    uint16_t current_raw = 0U;
    uint16_t voltage_raw = 0U;
    const companion_u5_power_adc_target_config_t *c;
    uint32_t sense_mv;
    uint32_t voltage_mv;
    uint64_t current_ma;
    if (sample == NULL) {
        return false;
    }
    *sample = (companion_u5_power_input_t){0};
    if (backend == NULL || backend->read_raw == NULL || !valid_config(&backend->config) ||
        !backend->read_raw(backend->context, COMPANION_U5_POWER_CURRENT_ADC_CHANNEL,
                           &current_raw) ||
        !backend->read_raw(backend->context, COMPANION_U5_POWER_VOLTAGE_ADC_CHANNEL,
                           &voltage_raw)) {
        return false;
    }
    c = &backend->config;
    if (current_raw > c->adc_full_scale || voltage_raw > c->adc_full_scale) {
        return false;
    }
    sense_mv =
        ((uint32_t)(current_raw - (current_raw > c->current_zero_raw ? (uint16_t)c->current_zero_raw
                                                                     : current_raw)) *
         c->adc_reference_mv) /
        c->adc_full_scale;
    voltage_mv = ((uint32_t)voltage_raw * c->adc_reference_mv) / c->adc_full_scale;
    voltage_mv = (uint32_t)(((uint64_t)voltage_mv * c->voltage_divider_numerator) /
                            c->voltage_divider_denominator);
    current_ma = (uint64_t)sense_mv * c->current_ma_per_mv;
    if (voltage_mv == 0U || voltage_mv > UINT16_MAX || current_ma > UINT16_MAX) {
        return false;
    }
    *sample = (companion_u5_power_input_t){.sample_valid = true,
                                           .external_power_present = true,
                                           .battery_per_mille = COMPANION_U5_POWER_BATTERY_SCALE,
                                           .rail_voltage_mv = (uint16_t)voltage_mv,
                                           .rail_current_ma = (uint16_t)current_ma,
                                           .rail_voltage_valid = true,
                                           .rail_sample_fresh = true,
                                           .rail_voltage_calibrated = true,
                                           .rail_sampled_at_ms = now_ms,
                                           .rail_maximum_sample_age_ms = c->maximum_sample_age_ms};
    return true;
}
