#ifndef COMPANION_S3_PERCEPTION_OBSERVATION_GATEWAY_H
#define COMPANION_S3_PERCEPTION_OBSERVATION_GATEWAY_H

#include "observation_protocol.h"
#include "perception_ai_adapter.h"

#include <stddef.h>
#include <stdint.h>

typedef struct {
    companion_s3_perception_source_t source;
    companion_s3_perception_kind_t perception_kind;
    companion_s3_perception_privacy_t privacy;
    companion_observation_kind_t fusion_kind;
    uint32_t event_id;
    uint32_t observed_at_ms;
    uint32_t ttl_ms;
    uint16_t confidence;
    int16_t valence;
    uint16_t arousal;
    uint8_t candidate_profile[COMPANION_OBSERVATION_PROFILE_SIZE];
    bool identity_authority_claimed;
    bool physical_intent_claimed;
} companion_s3_perception_observation_t;

/** S3 observation boundary. Only an event accepted by the S3 perception
 * privacy/time gate can be serialized. It has no UART, model or action I/O. */
size_t companion_s3_perception_observation_encode(
    companion_s3_perception_gate_t *gate, const companion_s3_perception_observation_t *observation,
    uint32_t now_ms, uint32_t sequence, uint8_t *bytes, size_t bytes_capacity);

#endif
