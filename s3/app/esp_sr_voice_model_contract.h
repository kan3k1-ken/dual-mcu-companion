#ifndef COMPANION_S3_ESP_SR_VOICE_MODEL_CONTRACT_H
#define COMPANION_S3_ESP_SR_VOICE_MODEL_CONTRACT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "companion_contracts.h"

#define COMPANION_S3_ESP_SR_MAX_COMMANDS (300U)
#define COMPANION_S3_ESP_SR_VOICE_MAX_PCM_SAMPLES (512U)

/* This module does not classify speech. ESP-SR MultiNet performs the neural
 * inference; this contract limits which model result identifiers may cross
 * into the U5-governed high-level intent boundary. */
typedef struct {
    uint16_t model_command_id;
    companion_intent_t intent;
} companion_s3_esp_sr_command_binding_t;

typedef enum {
    COMPANION_S3_ESP_SR_VOICE_EVENT_NONE = 0,
    COMPANION_S3_ESP_SR_VOICE_EVENT_WAKE,
    COMPANION_S3_ESP_SR_VOICE_EVENT_COMMAND
} companion_s3_esp_sr_voice_event_kind_t;

typedef struct {
    companion_s3_esp_sr_voice_event_kind_t kind;
    companion_intent_t intent;
    uint16_t confidence_milli;
} companion_s3_esp_sr_voice_event_t;

typedef struct {
    const companion_s3_esp_sr_command_binding_t *bindings;
    size_t binding_count;
    uint16_t minimum_confidence_milli;
    bool initialized;
} companion_s3_esp_sr_voice_model_contract_t;

bool companion_s3_esp_sr_voice_model_contract_init(
    companion_s3_esp_sr_voice_model_contract_t *contract,
    const companion_s3_esp_sr_command_binding_t *bindings, size_t binding_count,
    uint16_t minimum_confidence_milli);

bool companion_s3_esp_sr_voice_model_contract_accept_command(
    const companion_s3_esp_sr_voice_model_contract_t *contract, uint16_t model_command_id,
    uint16_t confidence_milli, companion_s3_esp_sr_voice_event_t *event);

#endif
