#ifndef COMPANION_S3_COTA_TRUST_COORDINATOR_H
#define COMPANION_S3_COTA_TRUST_COORDINATOR_H

#include "cota_trust_nvs.h"
#include "s3_cota_session_owner.h"

#define COMPANION_COTA_TRUST_WIRE_CAPSULE_BYTES 434U
#define COMPANION_COTA_TRUST_PEER_FRESH_MS 2000U

typedef struct {
    uint32_t transaction, predecessor_epoch, target_epoch;
    uint8_t predecessor_sha256[32], target_sha256[32], capsule_sha256[32];
} companion_cota_trust_identity_t;

typedef enum {
    COMPANION_COTA_TRUST_COORD_IDLE = 0,
    COMPANION_COTA_TRUST_COORD_PREPARE,
    COMPANION_COTA_TRUST_COORD_INTENT,
    COMPANION_COTA_TRUST_COORD_APPLY_PEER,
    COMPANION_COTA_TRUST_COORD_APPLY_LOCAL,
    COMPANION_COTA_TRUST_COORD_FINISH_PEER,
    COMPANION_COTA_TRUST_COORD_FINISH_LOCAL,
    COMPANION_COTA_TRUST_COORD_COMPLETE,
    COMPANION_COTA_TRUST_COORD_RECOVERY
} companion_cota_trust_coordinator_state_t;

typedef struct {
    uint32_t epoch, received_at_ms;
    uint8_t sha256[32], phase;
    bool valid;
} companion_cota_trust_peer_t;

/* Called in the existing serialized OTA owner, before every request/effect.
 * Bind current administrator, compiled-scope power/safety permissions, idle
 * firmware state and the deployment's authenticated fixed peer. A signature,
 * session, peer phase or client Boolean alone cannot satisfy this callback.
 * The NVS owner independently rechecks its own gate around every SDK write.
 * Callbacks must not reenter either owner. Inputs are borrowed for this call. */
typedef bool (*companion_cota_trust_coordinator_gate_fn)(
    void *context, const companion_cota_trust_identity_t *identity,
    companion_cota_trust_coordinator_state_t action, const companion_cota_trust_peer_t *peer);

typedef struct {
    companion_cota_trust_nvs_t *store;
    companion_s3_cota_session_owner_t *session_owner;
    companion_cota_trust_coordinator_gate_fn gate;
    void *context;
    companion_cota_trust_identity_t identity;
    companion_cota_trust_peer_t peer;
    companion_cota_trust_workspace_t workspace;
    companion_cota_trust_t current, target;
    uint8_t capsule[COMPANION_COTA_TRUST_WIRE_CAPSULE_BYTES];
    uint8_t payload[COMPANION_S3_COTA_PAYLOAD_BYTES];
    uint8_t response[COMPANION_S3_COTA_FRAME_BYTES], session[16];
    size_t capsule_bytes;
    uint32_t sequence, sent_at_ms, timeout_ms;
    companion_cota_trust_coordinator_state_t state;
    bool initialized, pending;
} companion_cota_trust_coordinator_t;

/* One existing application task owns all objects; no allocation, UART reader,
 * blocking wait or new RTOS task. Zero-initialize storage before init. */
bool companion_cota_trust_coordinator_init(companion_cota_trust_coordinator_t *owner,
                                           companion_cota_trust_nvs_t *store,
                                           companion_s3_cota_session_owner_t *session,
                                           companion_cota_trust_coordinator_gate_fn gate,
                                           void *context, uint32_t timeout_ms);

/* Verifies only same-key reaffirm against local protected state. NULL/0 resumes
 * the exact retained nonterminal capsule. A restart/new session clears all peer
 * evidence and starts with PREPARE again. The nonzero transaction is the LE
 * first capsule-digest word (zero maps to 1), reconstructed from durable bytes;
 * it is correlation only: all 32 hash bytes and signed identities are checked.
 * A different capsule cannot replace an active or uncertain operation. */
bool companion_cota_trust_coordinator_start(companion_cota_trust_coordinator_t *owner,
                                            const uint8_t *capsule, size_t bytes);

/* One request or one local durable phase per poll. Transport retries belong to
 * session_owner. Any uncertainty retains intent and enters RECOVERY; caller
 * must reopen failed NVS/reconcile the link before restarting the same capsule.
 * COMPLETE requires fresh exact FINISH plus terminal local protected readback.
 * It is Trust convergence, never firmware OTA completion or HIL acceptance. */
bool companion_cota_trust_coordinator_poll(companion_cota_trust_coordinator_t *owner,
                                           uint32_t now_ms);

#endif
