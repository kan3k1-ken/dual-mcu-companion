#ifndef COMPANION_S3_COTA_PAIR_FINALIZATION_H
#define COMPANION_S3_COTA_PAIR_FINALIZATION_H

#include "joint_ota_coordinator.h"
#include "s3_cota_decision_journal.h"
#include "s3_cota_floor_journal.h"
#include "s3_cota_snapshot.h"
#include "s3_cota_u5_health_owner.h"

typedef struct {
    uint32_t now_ms;
    uint32_t snapshot_received_ms;
    uint32_t health_received_ms;
    uint32_t s3_observed_ms;
    uint32_t s3_floor;
    uint32_t s3_counter;
    uint32_t trust_epoch;
    uint8_t s3_image_sha256[32];
    bool decision_readback_verified;
    bool snapshot_owner_verified;
    bool s3_confirmed;
    bool s3_healthy;
    bool physical_binding_verified;
    bool security_facts_verified;
    bool stable_power;
    bool u5_safe;
    companion_s3_cota_snapshot_t u5_snapshot;
    companion_s3_cota_u5_health_t u5_health;
} companion_s3_cota_pair_finalization_facts_t;

/* The caller supplies only target-owned, freshly read facts. The decision
 * body is rebuilt from local admission and its digest from durable readback. */
bool companion_s3_cota_pair_finalization_proven(
    const companion_joint_ota_t *coordinator,
    const uint8_t decision_body[COMPANION_S3_COTA_DECISION_BODY_BYTES],
    const uint8_t decision_sha256[32],
    const companion_s3_cota_pair_finalization_facts_t *facts,
    bool require_s3_floor_target);

bool companion_s3_cota_pair_finalization_event(
    const companion_joint_ota_t *coordinator,
    const uint8_t decision_body[COMPANION_S3_COTA_DECISION_BODY_BYTES],
    const uint8_t decision_sha256[32],
    const companion_s3_cota_pair_finalization_facts_t *facts,
    companion_joint_ota_event_t *event);

bool companion_s3_cota_pair_finalization_floor_authorized(
    const companion_joint_ota_t *coordinator,
    const uint8_t decision_body[COMPANION_S3_COTA_DECISION_BODY_BYTES],
    const uint8_t decision_sha256[32],
    const companion_s3_cota_pair_finalization_facts_t *facts,
    const companion_s3_cota_floor_record_t *current,
    const companion_s3_cota_floor_record_t *next);

#endif
