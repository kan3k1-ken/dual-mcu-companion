#ifndef COMPANION_U5_POWER_ADC_HAL_READER_H
#define COMPANION_U5_POWER_ADC_HAL_READER_H

#include <stdbool.h>
#include <stdint.h>

/* The target rail reader remains unavailable until its external circuit and
 * calibration have separately passed physical review. It clears raw on fail. */
bool companion_u5_power_adc_hal_read_raw(void *context, uint32_t channel, uint16_t *raw);

#endif
