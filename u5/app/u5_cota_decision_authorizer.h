#ifndef COMPANION_U5_COTA_DECISION_AUTHORIZER_H
#define COMPANION_U5_COTA_DECISION_AUTHORIZER_H

#include "u5_cota_admission_journal.h"
#include "u5_cota_health.h"
#include "u5_cota_snapshot.h"

#define COMPANION_U5_COTA_DECISION_HEALTH_WINDOW_MS 60000U
#define COMPANION_U5_COTA_DECISION_MAX_GAP_MS 2000U
#define COMPANION_U5_COTA_DECISION_PEER_FRESH_MS 2000U

/* All pointers remain caller-owned for one synchronous observation. The
 * provider must obtain peer_response_matched and the two sequence numbers
 * from the current reverse-SNAPSHOT session owner, not from peer payloads.
 * A nonce-derived session alone is not peer authentication: the independent
 * physical-binding and release-security facts must both be true. */
typedef struct {
    const companion_u5_cota_snapshot_t *local_snapshot;
    const companion_u5_cota_snapshot_t *peer_snapshot;
    const companion_u5_cota_health_t *local_health;
    uint8_t session[COMPANION_U5_COTA_PEER_FACTS_SESSION_BYTES];
    uint32_t peer_received_at_ms;
    uint32_t peer_snapshot_sequence;
    uint32_t outbound_sequence;
    bool peer_response_matched;
    bool physical_binding_verified;
    bool release_security_verified;
    bool stable_power_verified;
    bool motion_safe;
    /* Explicit USB policy permission, derived from fresh inhibited-board
     * health. Never a battery or actuator health claim. */
    bool usb_board_write_permitted;
} companion_u5_cota_decision_evidence_t;

static inline bool
companion_u5_cota_decision_write_permitted(const companion_u5_cota_decision_evidence_t *evidence) {
#if COMPANION_COTA_USB_BOARD_ONLY == 1
    return evidence != NULL && evidence->usb_board_write_permitted;
#else
    return evidence != NULL && evidence->stable_power_verified && evidence->motion_safe;
#endif
}

typedef bool (*companion_u5_cota_decision_evidence_read_fn)(
    void *context, uint32_t transaction, uint32_t now_ms,
    companion_u5_cota_decision_evidence_t *evidence);

typedef struct {
    companion_u5_cota_admission_storage_t storage;
    companion_u5_cota_decision_evidence_read_fn read_evidence;
    void *evidence_context;
    uint8_t body[U5_COTA_ADMIT_BODY_BYTES];
    uint8_t decision_sha256[32];
    uint8_t session[COMPANION_U5_COTA_PEER_FACTS_SESSION_BYTES];
    uint32_t healthy_since_ms;
    uint32_t last_healthy_ms;
    uint32_t last_outbound_sequence;
    uint32_t last_peer_snapshot_sequence;
    uint32_t last_peer_received_at_ms;
    uint32_t decide_requested_at_ms;
    uint32_t outbound_sequence_at_decide;
    uint32_t peer_decision_received_at_ms;
    bool initialized;
    bool active;
    bool decide_requested;
    bool peer_decision_proven;
    companion_u5_cota_admission_state_t scratch_admission;
} companion_u5_cota_decision_authorizer_t;

bool companion_u5_cota_decision_authorizer_init(
    companion_u5_cota_decision_authorizer_t *owner,
    const companion_u5_cota_admission_storage_t *storage,
    companion_u5_cota_decision_evidence_read_fn read_evidence, void *evidence_context);
bool companion_u5_cota_decision_id(const uint8_t body[U5_COTA_ADMIT_BODY_BYTES],
                                   uint8_t digest[32]);
void companion_u5_cota_decision_authorizer_invalidate(
    companion_u5_cota_decision_authorizer_t *owner);

/* Call from the serialized runtime task at least once every two seconds.
 * Each sample rereads the exact durable admission before obtaining fresh
 * evidence; absent, mismatched or discontinuous facts reset the window. */
bool companion_u5_cota_decision_authorizer_sample(companion_u5_cota_decision_authorizer_t *owner,
                                                  uint32_t now_ms);

/* Matches companion_cota_decision_prepare_fn. The first DECIDE request
 * deliberately returns unavailable and marks the reverse-SNAPSHOT sequence
 * barrier. A later same-session S3 SNAPSHOT must expose its exact durable
 * decision before the existing V3 journal can be written and reread. */
bool companion_u5_cota_decision_authorizer_prepare(
    void *context, uint32_t transaction, uint32_t now_ms,
    const uint8_t proposed[U5_COTA_ADMIT_BODY_BYTES],
    uint8_t durable_readback[U5_COTA_ADMIT_BODY_BYTES]);

#endif
