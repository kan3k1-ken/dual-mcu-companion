#ifndef COMPANION_S3_SESSION_BOOTSTRAP_REQUEST_H
#define COMPANION_S3_SESSION_BOOTSTRAP_REQUEST_H

#include "agent_state.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_S3_SESSION_BOOTSTRAP_BODY_CAPACITY (96U)

typedef struct {
    companion_role_t requested_role;
} companion_s3_session_bootstrap_body_t;

/**
 * Parses the deliberately narrow session-bootstrap request body. The only
 * accepted member is the string-valued `role`; session IDs, credentials,
 * biometric facts, confidence values, timestamps, and administrator grants are
 * never accepted from HTTP. The input is a bounded byte span and the output is
 * written only on success. No allocation, I/O, or authentication occurs here.
 */
bool companion_s3_session_bootstrap_parse_body(const uint8_t *body, size_t body_length,
                                               companion_s3_session_bootstrap_body_t *parsed);

#endif
