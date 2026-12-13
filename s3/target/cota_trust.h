#ifndef COMPANION_S3_COTA_TRUST_H
#define COMPANION_S3_COTA_TRUST_H

#include "cota_package.h"

#define COMPANION_COTA_TRUST_BYTES 512U
#define COMPANION_COTA_ROTATION_BYTES 1024U

typedef struct {
    char environment[12];
    uint32_t epoch;
    companion_cota_key_t keys[2];
} companion_cota_trust_t;

typedef struct {
    uint8_t payload[512], signature_input[640], encoded_policy[COMPANION_COTA_TRUST_BYTES];
    companion_cota_trust_t candidate;
} companion_cota_trust_workspace_t;

typedef enum {
    COMPANION_COTA_TRUST_OK = 0,
    COMPANION_COTA_TRUST_ALREADY_APPLIED,
    COMPANION_COTA_TRUST_INVALID,
    COMPANION_COTA_TRUST_SIGNER_REJECTED,
    COMPANION_COTA_TRUST_SIGNATURE_REJECTED,
    COMPANION_COTA_TRUST_TRANSITION_REJECTED
} companion_cota_trust_result_t;

/* Single task owner; workspace and outputs must not alias inputs or each other.
 * A decoded snapshot is not authenticated: input must come from protected
 * storage/provisioning or a verified successor, never an HTTP/SD trust root.
 * Decode, rotate and bind publish output only on success. */
bool companion_cota_trust_decode(const uint8_t *data, size_t bytes, companion_cota_trust_t *out);
bool companion_cota_trust_encode(const companion_cota_trust_t *state, uint8_t *out, size_t capacity,
                                 size_t *bytes);
companion_cota_trust_result_t
companion_cota_trust_rotate(const companion_cota_trust_t *current, const uint8_t *capsule,
                            size_t bytes, companion_cota_trust_workspace_t *workspace,
                            companion_cota_trust_t *out);

/* Policy.environment is the immutable deployment environment and must match.
 * Keeps channel, hardware, source versions and counters supplied by the owner. */
bool companion_cota_trust_bind(const companion_cota_trust_t *state,
                               companion_cota_policy_t *policy);

#endif
