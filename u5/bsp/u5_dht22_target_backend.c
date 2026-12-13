#include "u5_dht22_target_backend.h"

#include <stddef.h>

static bool valid_bus(const companion_u5_dht22_target_bus_t *bus) {
    return bus != NULL && bus->set_output != NULL && bus->set_input != NULL &&
           bus->read_level != NULL && bus->delay_us != NULL && bus->micros != NULL &&
           ((bus->enter_capture_critical == NULL) == (bus->exit_capture_critical == NULL));
}

static void exit_capture_critical(const companion_u5_dht22_target_bus_t *bus) {
    if (bus->exit_capture_critical != NULL) {
        bus->exit_capture_critical(bus->context);
    }
}

static bool elapsed_before(uint32_t now_us, uint32_t then_us, uint32_t interval_us) {
    return (uint32_t)(now_us - then_us) < interval_us;
}

static bool wait_for_level(const companion_u5_dht22_target_bus_t *bus, bool expected,
                           uint32_t timeout_us) {
    const uint32_t started_us = bus->micros(bus->context);
    /* The target microsecond source is normally DWT->CYCCNT. Keep an
     * independent bounded escape in case debug/clock reconfiguration stops
     * that source while the GPIO remains at the wrong level. */
    const uint32_t max_polls = timeout_us > UINT32_MAX / 16U ? UINT32_MAX : timeout_us * 16U + 1U;
    uint32_t polls = 0U;
    while (bus->read_level(bus->context) != expected) {
        if ((uint32_t)(bus->micros(bus->context) - started_us) >= timeout_us) {
            return false;
        }
        if (polls++ >= max_polls) {
            return false;
        }
        bus->delay_us(bus->context, 1U);
    }
    return true;
}

static void clear_sample(companion_u5_dht22_sample_t *sample) {
    if (sample != NULL) {
        *sample = (companion_u5_dht22_sample_t){0};
    }
}

static bool publish_cached_if_fresh(companion_u5_dht22_target_backend_t *backend, uint32_t now_us,
                                    companion_u5_dht22_sample_t *sample) {
    if (backend->has_sample &&
        elapsed_before(now_us, backend->last_valid_us, COMPANION_U5_DHT22_STALE_GRACE_US)) {
        *sample = backend->cached_sample;
        return true;
    }

    clear_sample(&backend->cached_sample);
    backend->has_sample = false;
    return false;
}

bool companion_u5_dht22_target_backend_init(companion_u5_dht22_target_backend_t *backend,
                                            const companion_u5_dht22_target_bus_t *bus) {
    if (backend == NULL || !valid_bus(bus)) {
        return false;
    }
    *backend = (companion_u5_dht22_target_backend_t){.bus = *bus, .initialized = true};
    backend->bus.set_input(backend->bus.context);
    return true;
}

bool companion_u5_dht22_target_backend_read(companion_u5_dht22_target_backend_t *backend,
                                            uint32_t now_us, companion_u5_dht22_sample_t *sample) {
    uint16_t high_pulses[COMPANION_U5_DHT22_BIT_COUNT];
    companion_u5_dht22_sample_t decoded_sample;
    size_t index;

    clear_sample(sample);
    if (backend == NULL || sample == NULL || !backend->initialized || !valid_bus(&backend->bus)) {
        return false;
    }
    if (backend->has_attempted_read &&
        elapsed_before(now_us, backend->last_read_us, COMPANION_U5_DHT22_MIN_INTERVAL_US)) {
        return publish_cached_if_fresh(backend, now_us, sample);
    }

    /* Rate-limit failed attempts too: a disconnected sensor must not occupy
     * the runtime task every cycle. */
    backend->last_read_us = now_us;
    backend->has_attempted_read = true;
    if (backend->read_attempts != UINT32_MAX) {
        ++backend->read_attempts;
    }

    backend->bus.set_output(backend->bus.context, true);
    backend->bus.delay_us(backend->bus.context, COMPANION_U5_DHT22_START_LOW_US);
    backend->bus.set_output(backend->bus.context, false);
    backend->bus.set_input(backend->bus.context);

    /* The response and all 40 data bits form one timing-sensitive window.
     * A target may suppress scheduler preemption here; it must provide both
     * callbacks, and every exit below releases the window exactly once. */
    if (backend->bus.enter_capture_critical != NULL) {
        backend->bus.enter_capture_critical(backend->bus.context);
    }

    /* Sensor response: low 80 us, high 80 us, then the first data low/high. */
    if (!wait_for_level(&backend->bus, false, COMPANION_U5_DHT22_RESPONSE_TIMEOUT_US) ||
        !wait_for_level(&backend->bus, true, COMPANION_U5_DHT22_RESPONSE_TIMEOUT_US) ||
        !wait_for_level(&backend->bus, false, COMPANION_U5_DHT22_RESPONSE_TIMEOUT_US)) {
        backend->bus.set_input(backend->bus.context);
        exit_capture_critical(&backend->bus);
        if (backend->response_timeouts != UINT32_MAX) {
            ++backend->response_timeouts;
        }
        backend->last_result = COMPANION_U5_DHT22_TARGET_RESULT_RESPONSE_TIMEOUT;
        return publish_cached_if_fresh(backend, now_us, sample);
    }

    for (index = 0U; index < COMPANION_U5_DHT22_BIT_COUNT; ++index) {
        uint32_t high_started_us;
        if (!wait_for_level(&backend->bus, true, COMPANION_U5_DHT22_RESPONSE_TIMEOUT_US)) {
            backend->bus.set_input(backend->bus.context);
            exit_capture_critical(&backend->bus);
            if (backend->bit_timeouts != UINT32_MAX) {
                ++backend->bit_timeouts;
            }
            if (backend->bit_rise_timeouts != UINT32_MAX) {
                ++backend->bit_rise_timeouts;
            }
            backend->last_result = COMPANION_U5_DHT22_TARGET_RESULT_BIT_RISE_TIMEOUT;
            return publish_cached_if_fresh(backend, now_us, sample);
        }
        high_started_us = backend->bus.micros(backend->bus.context);
        if (!wait_for_level(&backend->bus, false, COMPANION_U5_DHT22_BIT_TIMEOUT_US)) {
            backend->bus.set_input(backend->bus.context);
            exit_capture_critical(&backend->bus);
            if (backend->bit_timeouts != UINT32_MAX) {
                ++backend->bit_timeouts;
            }
            if (backend->bit_fall_timeouts != UINT32_MAX) {
                ++backend->bit_fall_timeouts;
            }
            backend->last_result = COMPANION_U5_DHT22_TARGET_RESULT_BIT_FALL_TIMEOUT;
            return publish_cached_if_fresh(backend, now_us, sample);
        }
        high_pulses[index] =
            (uint16_t)(backend->bus.micros(backend->bus.context) - high_started_us);
    }
    backend->bus.set_input(backend->bus.context);
    exit_capture_critical(&backend->bus);

    backend->last_decoder_result =
        companion_u5_dht22_decode(high_pulses, COMPANION_U5_DHT22_BIT_COUNT, &decoded_sample);
    if (backend->last_decoder_result != COMPANION_U5_DHT22_OK) {
        if (backend->decode_rejections != UINT32_MAX) {
            ++backend->decode_rejections;
        }
        backend->last_result = COMPANION_U5_DHT22_TARGET_RESULT_DECODE_REJECTED;
        return publish_cached_if_fresh(backend, now_us, sample);
    }
    backend->cached_sample = decoded_sample;
    backend->last_valid_us = now_us;
    backend->has_sample = true;
    if (backend->valid_samples != UINT32_MAX) {
        ++backend->valid_samples;
    }
    backend->last_result = COMPANION_U5_DHT22_TARGET_RESULT_VALID_SAMPLE;
    *sample = backend->cached_sample;
    return true;
}
