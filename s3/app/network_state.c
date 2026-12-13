#include "network_state.h"

#include <stddef.h>

#define COMPANION_S3_NETWORK_STATE_NO_EVENT 0U
#define COMPANION_S3_NETWORK_STATE_ENCODING_BIAS 1U

static bool valid_connectivity(companion_s3_connectivity_t connectivity) {
    return connectivity >= COMPANION_S3_CONNECTIVITY_UNKNOWN &&
           connectivity <= COMPANION_S3_CONNECTIVITY_ONLINE;
}

void companion_s3_network_state_init(companion_s3_network_state_t *state) {
    if (state != NULL) {
        atomic_init(&state->encoded_snapshot, COMPANION_S3_NETWORK_STATE_NO_EVENT);
    }
}

bool companion_s3_network_state_set(companion_s3_network_state_t *state,
                                    companion_s3_connectivity_t connectivity) {
    if (state == NULL || !valid_connectivity(connectivity)) {
        return false;
    }
    atomic_store_explicit(&state->encoded_snapshot,
                          (unsigned int)connectivity + COMPANION_S3_NETWORK_STATE_ENCODING_BIAS,
                          memory_order_release);
    return true;
}

bool companion_s3_network_state_read(void *context, companion_s3_connectivity_t *connectivity) {
    companion_s3_network_state_t *state = (companion_s3_network_state_t *)context;
    unsigned int encoded_snapshot;
    companion_s3_connectivity_t snapshot;

    if (state == NULL || connectivity == NULL) {
        return false;
    }
    encoded_snapshot = atomic_load_explicit(&state->encoded_snapshot, memory_order_acquire);
    if (encoded_snapshot == COMPANION_S3_NETWORK_STATE_NO_EVENT) {
        return false;
    }
    snapshot =
        (companion_s3_connectivity_t)(encoded_snapshot - COMPANION_S3_NETWORK_STATE_ENCODING_BIAS);
    if (!valid_connectivity(snapshot)) {
        return false;
    }
    *connectivity = snapshot;
    return true;
}
