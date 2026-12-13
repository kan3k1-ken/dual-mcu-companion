#include "environment_service.h"

#include "companion_contracts.h"

#include <stddef.h>

static companion_environment_result_t invalid_result(void) {
    return (companion_environment_result_t){
        .valid = false,
        .pending = false,
        .alert_ready = false,
        .condition = COMPANION_ENVIRONMENT_CONDITION_NONE,
    };
}

static bool valid_config(const companion_environment_config_t *config) {
    return (config != NULL) &&
           (config->temperature_min_centi_c <= config->temperature_max_centi_c) &&
           (config->humidity_min_centipercent <= config->humidity_max_centipercent);
}

static companion_environment_condition_t
evaluate_condition(const companion_environment_config_t *config,
                   const companion_environment_sample_t *sample) {
    if (sample->temperature_centi_c < config->temperature_min_centi_c) {
        return COMPANION_ENVIRONMENT_CONDITION_TEMPERATURE_LOW;
    }
    if (sample->temperature_centi_c > config->temperature_max_centi_c) {
        return COMPANION_ENVIRONMENT_CONDITION_TEMPERATURE_HIGH;
    }
    if (sample->humidity_centipercent < config->humidity_min_centipercent) {
        return COMPANION_ENVIRONMENT_CONDITION_HUMIDITY_LOW;
    }
    if (sample->humidity_centipercent > config->humidity_max_centipercent) {
        return COMPANION_ENVIRONMENT_CONDITION_HUMIDITY_HIGH;
    }
    return COMPANION_ENVIRONMENT_CONDITION_NONE;
}

static void clear_state(companion_environment_state_t *state) {
    state->condition = COMPANION_ENVIRONMENT_CONDITION_NONE;
    state->condition_started_ms = 0U;
    state->condition_reported = false;
    state->last_evaluated_ms = 0U;
    state->has_last_evaluated = false;
}

static void clear_condition(companion_environment_state_t *state) {
    state->condition = COMPANION_ENVIRONMENT_CONDITION_NONE;
    state->condition_started_ms = 0U;
    state->condition_reported = false;
}

companion_environment_result_t
companion_environment_evaluate(companion_environment_state_t *state,
                               const companion_environment_config_t *config,
                               const companion_environment_sample_t *sample, uint32_t now_ms) {
    companion_environment_condition_t condition;
    companion_environment_result_t result;
    uint32_t elapsed_ms;

    if ((state == NULL) || !valid_config(config) || (sample == NULL) || !sample->valid) {
        if (state != NULL) {
            clear_state(state);
        }
        return invalid_result();
    }

    if (state->has_last_evaluated &&
        ((now_ms - state->last_evaluated_ms) >= COMPANION_MAX_MONOTONIC_INTERVAL_MS)) {
        clear_state(state);
        return invalid_result();
    }
    state->last_evaluated_ms = now_ms;
    state->has_last_evaluated = true;

    condition = evaluate_condition(config, sample);
    if (condition == COMPANION_ENVIRONMENT_CONDITION_NONE) {
        clear_condition(state);
        return (companion_environment_result_t){
            .valid = true,
            .pending = false,
            .alert_ready = false,
            .condition = COMPANION_ENVIRONMENT_CONDITION_NONE,
        };
    }

    if (state->condition != condition) {
        state->condition = condition;
        state->condition_started_ms = now_ms;
        state->condition_reported = false;
    }

    elapsed_ms = now_ms - state->condition_started_ms;
    if (elapsed_ms >= COMPANION_MAX_MONOTONIC_INTERVAL_MS) {
        clear_state(state);
        return invalid_result();
    }

    result.valid = true;
    result.condition = condition;
    result.alert_ready = false;
    if (!state->condition_reported && (elapsed_ms >= COMPANION_ENVIRONMENT_ALERT_DELAY_MS)) {
        state->condition_reported = true;
        result.alert_ready = true;
    }
    result.pending = !state->condition_reported;
    return result;
}
