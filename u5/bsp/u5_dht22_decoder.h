#ifndef COMPANION_U5_DHT22_DECODER_H
#define COMPANION_U5_DHT22_DECODER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_U5_DHT22_BIT_COUNT (40U)

typedef enum {
    COMPANION_U5_DHT22_OK = 0,
    COMPANION_U5_DHT22_INVALID_INPUT,
    COMPANION_U5_DHT22_TIMING_ERROR,
    COMPANION_U5_DHT22_CHECKSUM_ERROR,
    COMPANION_U5_DHT22_RANGE_ERROR
} companion_u5_dht22_result_t;

typedef struct {
    bool valid;
    int16_t temperature_centi_c;
    uint16_t humidity_centipercent;
} companion_u5_dht22_sample_t;

/**
 * Decodes the 40 captured DHT22 high-pulse durations. Valid zero pulses are
 * 20..35 us and valid one pulses are 60..85 us; all other durations fail
 * closed. This function performs no GPIO, timer, allocation, I/O or blocking.
 */
companion_u5_dht22_result_t companion_u5_dht22_decode(const uint16_t *high_pulse_us,
                                                      size_t pulse_count,
                                                      companion_u5_dht22_sample_t *sample);

#endif
