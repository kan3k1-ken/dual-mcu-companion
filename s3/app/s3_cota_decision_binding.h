#ifndef COMPANION_S3_COTA_DECISION_BINDING_H
#define COMPANION_S3_COTA_DECISION_BINDING_H

#include "joint_ota_coordinator.h"
#include "s3_cota_decision_journal.h"

#include <stdbool.h>
#include <stdint.h>

/* Every field is supplied by a serialized, target-owned provider. A TRIAL
 * acknowledgement, heartbeat or client request cannot establish these facts. */
typedef struct {
    uint32_t now_ms;
    uint32_t local_observed_at_ms;
    uint32_t peer_observed_at_ms;
    uint32_t s3_security_counter;
    uint32_t u5_security_counter;
    uint8_t s3_image_sha256[32];
    uint8_t u5_image_sha256[32];
    bool admission_revalidated;
    bool session_established;
    bool physical_binding_verified;
    bool security_facts_verified;
    bool s3_candidate_running;
    bool u5_candidate_running;
    bool new_pair_verified;
    bool s3_healthy;
    bool u5_healthy;
    bool link_healthy;
    bool stable_power;
    bool u5_safe;
} companion_s3_cota_decision_facts_t;

/* A missing or stale fact emits an unhealthy sample so any prior volatile
 * health window is cleared. Only the coordinator can advance the 60 s window. */
bool companion_s3_cota_health_sample_event(
    const companion_joint_ota_t *coordinator,
    const uint8_t expected[COMPANION_S3_COTA_DECISION_BODY_BYTES],
    const companion_s3_cota_decision_facts_t *facts, companion_joint_ota_event_t *event);

/* Authorization is separate from persistence. The expected body must be
 * rebuilt from the revalidated durable admission, never from a peer payload.
 * A prior different decision requires explicit reconciliation. */
bool companion_s3_cota_decision_authorized(
    const companion_joint_ota_t *coordinator,
    const uint8_t expected[COMPANION_S3_COTA_DECISION_BODY_BYTES],
    const uint8_t proposed[COMPANION_S3_COTA_DECISION_BODY_BYTES],
    const companion_s3_cota_decision_snapshot_t *current,
    const companion_s3_cota_decision_facts_t *facts);

/* The caller derives peer_decision_proven from a fresh, later-sequence U5
 * durable-decision SNAPSHOT on the current COTA session. A DECIDE ACK or a
 * cached logging flag is insufficient. This gate authorizes only the local
 * ESP-IDF pending-image confirmation, not coordinator completion or floors. */
bool companion_s3_cota_local_confirmation_authorized(
    const companion_joint_ota_t *coordinator,
    const uint8_t expected[COMPANION_S3_COTA_DECISION_BODY_BYTES],
    const companion_s3_cota_decision_snapshot_t *current,
    const companion_s3_cota_decision_facts_t *facts, bool peer_decision_proven);

#endif
