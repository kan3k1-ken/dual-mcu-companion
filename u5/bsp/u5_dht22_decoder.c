#include "u5_dht22_decoder.h"

#define DHT22_ZERO_MIN_US (20U)
#define DHT22_ZERO_MAX_US (35U)
#define DHT22_ONE_MIN_US (60U)
#define DHT22_ONE_MAX_US (85U)
#define DHT22_HUMIDITY_MAX_TENTHS (1000U)
#define DHT22_TEMPERATURE_MIN_TENTHS (-400)
#define DHT22_TEMPERATURE_MAX_TENTHS (800)

static void invalidate(companion_u5_dht22_sample_t *sample) {
    if (sample != NULL) {
        *sample = (companion_u5_dht22_sample_t){0};
    }
}

static bool decode_bit(uint16_t pulse_us, uint8_t *bit) {
    if (pulse_us >= DHT22_ZERO_MIN_US && pulse_us <= DHT22_ZERO_MAX_US) {
        *bit = 0U;
        return true;
    }
    if (pulse_us >= DHT22_ONE_MIN_US && pulse_us <= DHT22_ONE_MAX_US) {
        *bit = 1U;
        return true;
    }
    return false;
}

companion_u5_dht22_result_t companion_u5_dht22_decode(const uint16_t *high_pulse_us,
                                                      size_t pulse_count,
                                                      companion_u5_dht22_sample_t *sample) {
    uint8_t bytes[5] = {0};
    uint16_t humidity_tenths;
    uint16_t temperature_magnitude_tenths;
    int16_t temperature_tenths;
    uint8_t checksum;
    size_t bit_index;

    if (high_pulse_us == NULL || sample == NULL || pulse_count != COMPANION_U5_DHT22_BIT_COUNT) {
        invalidate(sample);
        return COMPANION_U5_DHT22_INVALID_INPUT;
    }
    invalidate(sample);

    for (bit_index = 0U; bit_index < COMPANION_U5_DHT22_BIT_COUNT; ++bit_index) {
        uint8_t bit;
        if (!decode_bit(high_pulse_us[bit_index], &bit)) {
            return COMPANION_U5_DHT22_TIMING_ERROR;
        }
        bytes[bit_index / 8U] = (uint8_t)((bytes[bit_index / 8U] << 1U) | bit);
    }

    checksum = (uint8_t)(bytes[0] + bytes[1] + bytes[2] + bytes[3]);
    if (checksum != bytes[4]) {
        return COMPANION_U5_DHT22_CHECKSUM_ERROR;
    }

    humidity_tenths = (uint16_t)(((uint16_t)bytes[0] << 8U) | bytes[1]);
    temperature_magnitude_tenths = (uint16_t)((((uint16_t)bytes[2] & 0x7FU) << 8U) | bytes[3]);
    temperature_tenths = (int16_t)temperature_magnitude_tenths;
    if ((bytes[2] & 0x80U) != 0U) {
        temperature_tenths = (int16_t)-temperature_tenths;
    }

    if (humidity_tenths > DHT22_HUMIDITY_MAX_TENTHS ||
        temperature_tenths < DHT22_TEMPERATURE_MIN_TENTHS ||
        temperature_tenths > DHT22_TEMPERATURE_MAX_TENTHS) {
        return COMPANION_U5_DHT22_RANGE_ERROR;
    }

    sample->valid = true;
    sample->temperature_centi_c = (int16_t)(temperature_tenths * 10);
    sample->humidity_centipercent = (uint16_t)(humidity_tenths * 10U);
    return COMPANION_U5_DHT22_OK;
}
