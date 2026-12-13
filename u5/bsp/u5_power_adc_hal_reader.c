#include "u5_power_adc_hal_reader.h"

#include <stddef.h>

bool companion_u5_power_adc_hal_read_raw(void *context, uint32_t channel, uint16_t *raw) {
    /* PC4/PC5 are reserved for a separate servo-rail conditioning circuit,
     * but that circuit and its calibration have not been verified on this
     * board. A floating ADC input must never become a nominal OTA power fact. */
    (void)context;
    (void)channel;
    if (raw != NULL) {
        *raw = 0U;
    }
    return false;
}
