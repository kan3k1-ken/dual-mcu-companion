#include "power_policy.h"
#include "u5_power_adc_hal_reader.h"
#include "u5_power_adc_target_backend.h"

#include <assert.h>
#include <stddef.h>
#include <stdint.h>

int main(void) {
    uint16_t raw = UINT16_MAX;
    companion_u5_power_adc_target_backend_t backend;
    companion_u5_power_input_t sample = {.sample_valid = true};
    const companion_u5_power_adc_target_config_t config = {
        .adc_full_scale = 16383U,
        .adc_reference_mv = 3300U,
        .voltage_divider_numerator = 2U,
        .voltage_divider_denominator = 1U,
        .current_zero_raw = 0U,
        .current_ma_per_mv = 1U,
        .maximum_sample_age_ms = 250U,
    };

    assert(!companion_u5_power_adc_hal_read_raw(
        NULL, COMPANION_U5_POWER_CURRENT_ADC_CHANNEL, &raw));
    assert(raw == 0U);

    raw = UINT16_MAX;
    assert(!companion_u5_power_adc_hal_read_raw(
        NULL, COMPANION_U5_POWER_VOLTAGE_ADC_CHANNEL, &raw));
    assert(raw == 0U);

    raw = UINT16_MAX;
    assert(!companion_u5_power_adc_hal_read_raw(NULL, UINT32_MAX, &raw));
    assert(raw == 0U);

    assert(!companion_u5_power_adc_hal_read_raw(
        NULL, COMPANION_U5_POWER_VOLTAGE_ADC_CHANNEL, NULL));

    assert(companion_u5_power_adc_target_init(
        &backend, companion_u5_power_adc_hal_read_raw, NULL, &config));
    assert(!companion_u5_power_adc_target_read(&backend, 42U, &sample));
    assert(!sample.sample_valid);
    const companion_u5_power_result_t decision = companion_u5_power_evaluate(&sample);
    assert(!decision.valid);
    assert(!decision.high_load_allowed);
    return 0;
}
