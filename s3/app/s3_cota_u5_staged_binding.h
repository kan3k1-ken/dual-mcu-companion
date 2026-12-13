#ifndef COMPANION_S3_COTA_U5_STAGED_BINDING_H
#define COMPANION_S3_COTA_U5_STAGED_BINDING_H

#include "joint_ota_coordinator.h"
#include "s3_cota_image_sender.h"

#include <stdbool.h>
#include <stdint.h>

/* Facts are supplied by the existing serialized owner. This helper only
 * assembles an event; it never persists coordinator state or authorizes a
 * missing physical predicate. */
typedef struct {
    uint32_t transaction_id;
    uint32_t now_ms;
    bool session_established;
    bool manifest_matches;
    bool s3_candidate_verified;
    bool u5_candidate_verified;
    bool transitional_pair_verified;
    bool link_healthy;
    bool stable_power;
    bool u5_safe;
} companion_s3_cota_u5_staged_facts_t;

/* Produce one U5_STAGED event only after IMAGE_FINISH reached READY and every
 * trusted pair/power/safety predicate is present. The coordinator remains
 * unchanged until its normal durable step consumes the returned event. */
bool companion_s3_cota_u5_staged_event(const companion_joint_ota_t *coordinator,
                                       const companion_s3_cota_image_sender_t *sender,
                                       const companion_s3_cota_u5_staged_facts_t *facts,
                                       companion_joint_ota_event_t *event);

#endif
