#ifndef COMPANION_U5_COTA_PEER_FACTS_H
#define COMPANION_U5_COTA_PEER_FACTS_H

#include "u5_cota_admission_target.h"

#include <stdbool.h>
#include <stdint.h>

#define COMPANION_U5_COTA_PEER_FACTS_SESSION_BYTES 16U
#define COMPANION_U5_COTA_PEER_FACTS_MAX_AGE_MS 5000U

typedef struct {
    uint8_t session[COMPANION_U5_COTA_PEER_FACTS_SESSION_BYTES];
    uint8_t manifest_sha256[COMPANION_U5_COTA_HASH_BYTES];
    uint32_t transaction;
    uint32_t observed_at_ms;
    companion_u5_cota_image_facts_t image;
    bool authenticated;
    bool durable;
} companion_u5_cota_peer_facts_record_t;

typedef struct companion_u5_cota_peer_facts_owner {
    companion_u5_cota_peer_facts_record_t record;
    uint8_t active_session[COMPANION_U5_COTA_PEER_FACTS_SESSION_BYTES];
    uint32_t now_ms;
    bool initialized;
    bool present;
    bool active_session_valid;
    bool clock_valid;
} companion_u5_cota_peer_facts_owner_t;

/* No transport or storage side effects occur here. A future COTA SNAPSHOT
 * handler publishes only after independently checking the S3 response and its
 * durable journal. */
bool companion_u5_cota_peer_facts_init(companion_u5_cota_peer_facts_owner_t *owner);
void companion_u5_cota_peer_facts_invalidate(companion_u5_cota_peer_facts_owner_t *owner);
/* The COTA runtime calls these from its serialized owner before admission is
 * serviced. A session change invalidates facts from the previous boot/link. */
bool companion_u5_cota_peer_facts_set_active_session(
    companion_u5_cota_peer_facts_owner_t *owner,
    const uint8_t session[COMPANION_U5_COTA_PEER_FACTS_SESSION_BYTES]);
void companion_u5_cota_peer_facts_clear_active_session(companion_u5_cota_peer_facts_owner_t *owner);
void companion_u5_cota_peer_facts_set_now(companion_u5_cota_peer_facts_owner_t *owner,
                                          uint32_t now_ms);
bool companion_u5_cota_peer_facts_publish(
    companion_u5_cota_peer_facts_owner_t *owner,
    const uint8_t session[COMPANION_U5_COTA_PEER_FACTS_SESSION_BYTES], uint32_t transaction,
    const uint8_t manifest_sha256[COMPANION_U5_COTA_HASH_BYTES],
    const companion_u5_cota_image_facts_t *image, uint32_t observed_at_ms, bool authenticated,
    bool durable);

/* Strong callback used by the admission target. It checks the exact current
 * transaction and manifest identity before exposing a peer image fact. */
bool companion_u5_cota_peer_facts_read_bound(void *context,
                                             const u5_cota_admit_selection_t *selection,
                                             const companion_u5_cota_manifest_t *manifest,
                                             companion_u5_cota_image_facts_t *image);

#endif
