#ifndef COMPANION_U5_POWER_ADC_TARGET_BACKEND_H
#define COMPANION_U5_POWER_ADC_TARGET_BACKEND_H

#include "power_policy.h"

#include <stdbool.h>
#include <stdint.h>

/* Reserved by the verified STM32U575 package pinout. */
#define COMPANION_U5_POWER_CURRENT_ADC_CHANNEL 13U /* PC4 / ADC1_IN13 */
#define COMPANION_U5_POWER_VOLTAGE_ADC_CHANNEL 14U /* PC5 / ADC1_IN14 */

typedef bool (*companion_u5_power_adc_raw_read_fn)(void *context, uint32_t channel, uint16_t *raw);

typedef struct {
    uint32_t adc_full_scale;
    uint32_t adc_reference_mv;
    uint32_t voltage_divider_numerator;
    uint32_t voltage_divider_denominator;
    uint32_t current_zero_raw;
    uint32_t current_ma_per_mv;
    uint32_t maximum_sample_age_ms;
} companion_u5_power_adc_target_config_t;

typedef struct {
    companion_u5_power_adc_raw_read_fn read_raw;
    void *context;
    companion_u5_power_adc_target_config_t config;
} companion_u5_power_adc_target_backend_t;

bool companion_u5_power_adc_target_init(companion_u5_power_adc_target_backend_t *backend,
                                        companion_u5_power_adc_raw_read_fn read_raw, void *context,
                                        const companion_u5_power_adc_target_config_t *config);

bool companion_u5_power_adc_target_read(const companion_u5_power_adc_target_backend_t *backend,
                                        uint32_t now_ms, companion_u5_power_input_t *sample);

#endif
