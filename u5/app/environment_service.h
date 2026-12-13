#ifndef COMPANION_U5_ENVIRONMENT_SERVICE_H
#define COMPANION_U5_ENVIRONMENT_SERVICE_H

#include <stdbool.h>
#include <stdint.h>

#define COMPANION_ENVIRONMENT_ALERT_DELAY_MS (600000U)

typedef enum {
    COMPANION_ENVIRONMENT_CONDITION_NONE = 0,
    COMPANION_ENVIRONMENT_CONDITION_TEMPERATURE_LOW,
    COMPANION_ENVIRONMENT_CONDITION_TEMPERATURE_HIGH,
    COMPANION_ENVIRONMENT_CONDITION_HUMIDITY_LOW,
    COMPANION_ENVIRONMENT_CONDITION_HUMIDITY_HIGH,
    COMPANION_ENVIRONMENT_CONDITION_COUNT
} companion_environment_condition_t;

typedef struct {
    int16_t temperature_min_centi_c;
    int16_t temperature_max_centi_c;
    uint16_t humidity_min_centipercent;
    uint16_t humidity_max_centipercent;
} companion_environment_config_t;

typedef struct {
    bool valid;
    int16_t temperature_centi_c;
    uint16_t humidity_centipercent;
} companion_environment_sample_t;

typedef struct {
    companion_environment_condition_t condition;
    uint32_t condition_started_ms;
    bool condition_reported;
    uint32_t last_evaluated_ms;
    bool has_last_evaluated;
} companion_environment_state_t;

typedef struct {
    bool valid;
    bool pending;
    bool alert_ready;
    companion_environment_condition_t condition;
} companion_environment_result_t;

/**
 * Owner: U5 environment task; caller serializes state and supplies a valid configuration
 * snapshot. Valid input: inclusive min/max ranges and one sampled temperature/humidity value;
 * invalid samples, configuration, or ambiguous elapsed intervals reset continuity and fail closed.
 * Return/error: reports a display/behavior-neutral condition and a one-shot alert_ready edge after
 * a continuous ten-minute violation. No sensor read, speech, UI render, allocation, I/O, or
 * blocking occurs. Call context: task or host-test; not an ISR. Blocking/timeout: none.
 */
companion_environment_result_t
companion_environment_evaluate(companion_environment_state_t *state,
                               const companion_environment_config_t *config,
                               const companion_environment_sample_t *sample, uint32_t now_ms);

#endif
