#ifndef COMPANION_S3_NETWORK_STATE_H
#define COMPANION_S3_NETWORK_STATE_H

#include "agent_state.h"

#include <stdbool.h>
#include <stdatomic.h>

typedef struct {
    atomic_uint encoded_snapshot;
} companion_s3_network_state_t;

void companion_s3_network_state_init(companion_s3_network_state_t *state);
bool companion_s3_network_state_set(companion_s3_network_state_t *state,
                                    companion_s3_connectivity_t connectivity);
bool companion_s3_network_state_read(void *context, companion_s3_connectivity_t *connectivity);

#endif
