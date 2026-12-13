#include "esp_sr_voice_model_contract.h"

#include <stddef.h>

static bool valid_intent(companion_intent_t intent) {
    return intent >= COMPANION_INTENT_STOP && intent < COMPANION_INTENT_COUNT;
}

static bool valid_bindings(const companion_s3_esp_sr_command_binding_t *bindings,
                           size_t binding_count) {
    if (bindings == NULL || binding_count == 0U ||
        binding_count > COMPANION_S3_ESP_SR_MAX_COMMANDS) {
        return false;
    }
    for (size_t index = 0U; index < binding_count; ++index) {
        if (bindings[index].model_command_id == 0U || !valid_intent(bindings[index].intent)) {
            return false;
        }
        for (size_t prior = 0U; prior < index; ++prior) {
            if (bindings[prior].model_command_id == bindings[index].model_command_id) {
                return false;
            }
        }
    }
    return true;
}

bool companion_s3_esp_sr_voice_model_contract_init(
    companion_s3_esp_sr_voice_model_contract_t *contract,
    const companion_s3_esp_sr_command_binding_t *bindings, size_t binding_count,
    uint16_t minimum_confidence_milli) {
    if (contract == NULL || minimum_confidence_milli > 1000U ||
        !valid_bindings(bindings, binding_count)) {
        return false;
    }
    *contract = (companion_s3_esp_sr_voice_model_contract_t){
        .bindings = bindings,
        .binding_count = binding_count,
        .minimum_confidence_milli = minimum_confidence_milli,
        .initialized = true,
    };
    return true;
}

bool companion_s3_esp_sr_voice_model_contract_accept_command(
    const companion_s3_esp_sr_voice_model_contract_t *contract, uint16_t model_command_id,
    uint16_t confidence_milli, companion_s3_esp_sr_voice_event_t *event) {
    if (event != NULL) {
        *event = (companion_s3_esp_sr_voice_event_t){
            .kind = COMPANION_S3_ESP_SR_VOICE_EVENT_NONE,
            .intent = COMPANION_INTENT_COUNT,
            .confidence_milli = confidence_milli,
        };
    }
    if (contract == NULL || event == NULL || !contract->initialized ||
        !valid_bindings(contract->bindings, contract->binding_count) || model_command_id == 0U ||
        confidence_milli > 1000U || confidence_milli < contract->minimum_confidence_milli) {
        return false;
    }
    for (size_t index = 0U; index < contract->binding_count; ++index) {
        if (contract->bindings[index].model_command_id == model_command_id) {
            event->kind = COMPANION_S3_ESP_SR_VOICE_EVENT_COMMAND;
            event->intent = contract->bindings[index].intent;
            return true;
        }
    }
    return false;
}
