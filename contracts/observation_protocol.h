#ifndef COMPANION_OBSERVATION_PROTOCOL_H
#define COMPANION_OBSERVATION_PROTOCOL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_OBSERVATION_SYNC_0 (0xC3U)
#define COMPANION_OBSERVATION_SYNC_1 (0x3CU)
#define COMPANION_OBSERVATION_PROTOCOL_VERSION (1U)
#define COMPANION_OBSERVATION_FRAME_TYPE (4U)
#define COMPANION_OBSERVATION_PROFILE_SIZE (32U)
#define COMPANION_OBSERVATION_FRAME_SIZE (68U)
#define COMPANION_OBSERVATION_MAX_TTL_MS (5000U)

typedef enum {
    COMPANION_OBSERVATION_SOURCE_CAMERA = 0,
    COMPANION_OBSERVATION_SOURCE_MICROPHONE,
    COMPANION_OBSERVATION_SOURCE_REPLAY,
    COMPANION_OBSERVATION_SOURCE_COUNT
} companion_observation_source_t;

typedef enum {
    COMPANION_OBSERVATION_KIND_VOICE_AFFECT = 0,
    COMPANION_OBSERVATION_KIND_VISION_AFFECT,
    COMPANION_OBSERVATION_KIND_TEXT_CONTEXT,
    COMPANION_OBSERVATION_KIND_COUNT
} companion_observation_kind_t;

typedef enum {
    COMPANION_OBSERVATION_PRIVACY_UNKNOWN = 0,
    COMPANION_OBSERVATION_PRIVACY_AUTHORIZED,
    COMPANION_OBSERVATION_PRIVACY_REVOKED
} companion_observation_privacy_t;

typedef enum {
    COMPANION_OBSERVATION_OK = 0,
    COMPANION_OBSERVATION_INVALID_ARGUMENT,
    COMPANION_OBSERVATION_INVALID_SYNC,
    COMPANION_OBSERVATION_INVALID_VERSION,
    COMPANION_OBSERVATION_INVALID_TYPE,
    COMPANION_OBSERVATION_INVALID_LENGTH,
    COMPANION_OBSERVATION_INVALID_VALUE,
    COMPANION_OBSERVATION_INVALID_CRC
} companion_observation_status_t;

typedef struct {
    uint32_t sequence;
    uint32_t event_id;
    uint32_t observed_at_ms;
    uint32_t ttl_ms;
    uint16_t confidence;
    companion_observation_source_t source;
    companion_observation_kind_t kind;
    companion_observation_privacy_t privacy;
    int16_t valence;
    uint16_t arousal;
    uint8_t candidate_profile[COMPANION_OBSERVATION_PROFILE_SIZE];
    bool identity_authority_claimed;
    bool physical_intent_claimed;
} companion_observation_frame_t;

/**
 * Owner: shared S3-to-U5 observation transport. Serializes one fixed-size,
 * caller-owned observation frame. It performs no I/O, allocation,
 * authorization or physical action; authority and privacy are rechecked by
 * U5 after decoding. Call context: task or host test; not an ISR.
 */
size_t companion_observation_encode(const companion_observation_frame_t *frame, uint8_t *bytes,
                                    size_t bytes_capacity);

/**
 * Owner: shared S3-to-U5 observation transport. Decodes exactly one frame
 * after framing, bounds and CRC verification. A successful decode is never
 * an authorization or a physical-action permission. Call context: task or
 * host test; not an ISR.
 */
companion_observation_status_t companion_observation_decode(const uint8_t *bytes,
                                                            size_t bytes_length,
                                                            companion_observation_frame_t *frame);

#endif
