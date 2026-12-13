#include "u5_cota_snapshot.h"

#include <stdio.h>
#include <string.h>

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #condition);                           \
            return 1;                                                                              \
        }                                                                                          \
    } while (0)

static void fill(uint8_t *bytes, size_t length, uint8_t seed) {
    for (size_t index = 0U; index < length; ++index) {
        bytes[index] = (uint8_t)(seed + (uint8_t)index);
    }
}

static companion_u5_cota_snapshot_t valid_snapshot(void) {
    companion_u5_cota_snapshot_t snapshot = {0};
    snapshot.flags = COMPANION_U5_COTA_SNAPSHOT_FLAG_VALID |
                     COMPANION_U5_COTA_SNAPSHOT_FLAG_CONFIRMED |
                     COMPANION_U5_COTA_SNAPSHOT_FLAG_TRUST_PRESENT |
                     COMPANION_U5_COTA_SNAPSHOT_FLAG_DECISION_PRESENT;
    snapshot.boot_slot = 1U;
    snapshot.trial_attempts = 2U;
    snapshot.security_counter = 9U;
    snapshot.rollback_floor = 7U;
    snapshot.trust_epoch = 3U;
    snapshot.observed_timestamp_ms = 1234U;
    fill(snapshot.image_sha256, sizeof(snapshot.image_sha256), 0x10U);
    fill(snapshot.trust_sha256, sizeof(snapshot.trust_sha256), 0x30U);
    fill(snapshot.durable_decision_sha256, sizeof(snapshot.durable_decision_sha256), 0x50U);
    memcpy(snapshot.hardware, "ESP32-S3", sizeof("ESP32-S3"));
    memcpy(snapshot.version, "s3-1.2.3", sizeof("s3-1.2.3"));
    return snapshot;
}

int main(void) {
    companion_u5_cota_snapshot_t snapshot = valid_snapshot();
    companion_u5_cota_snapshot_t decoded = {0};
    companion_u5_cota_peer_facts_owner_t owner = {0};
    companion_u5_cota_image_facts_t image = {0};
    companion_u5_cota_manifest_t manifest = {0};
    u5_cota_admit_selection_t selection = {.transaction = 17U};
    uint8_t wire[COMPANION_U5_COTA_SNAPSHOT_BYTES];
    uint8_t session[COMPANION_U5_COTA_PEER_FACTS_SESSION_BYTES];
    size_t length = 0U;

    fill(session, sizeof(session), 0x70U);
    fill(manifest.manifest_sha256, sizeof(manifest.manifest_sha256), 0x90U);
    CHECK(companion_u5_cota_snapshot_encode(&snapshot, wire, sizeof(wire), &length));
    CHECK(length == sizeof(wire));
    CHECK(companion_u5_cota_snapshot_decode(wire, length, &decoded));
    CHECK(memcmp(&snapshot, &decoded, sizeof(snapshot)) == 0);

    snapshot.trust_epoch = 0U;
    CHECK(companion_u5_cota_snapshot_encode(&snapshot, wire, sizeof(wire), &length));
    CHECK(companion_u5_cota_snapshot_decode(wire, length, &decoded));
    CHECK(decoded.trust_epoch == 0U && memcmp(&snapshot, &decoded, sizeof(snapshot)) == 0);
    snapshot.flags &= (uint16_t)~COMPANION_U5_COTA_SNAPSHOT_FLAG_TRUST_PRESENT;
    CHECK(!companion_u5_cota_snapshot_validate(&snapshot));
    snapshot.flags |= COMPANION_U5_COTA_SNAPSHOT_FLAG_TRUST_PRESENT;
    memset(snapshot.trust_sha256, 0, sizeof(snapshot.trust_sha256));
    CHECK(!companion_u5_cota_snapshot_validate(&snapshot));
    snapshot = valid_snapshot();
    CHECK(companion_u5_cota_snapshot_encode(&snapshot, wire, sizeof(wire), &length));

    CHECK(companion_u5_cota_peer_facts_init(&owner));
    CHECK(companion_u5_cota_peer_facts_set_active_session(&owner, session));
    companion_u5_cota_peer_facts_set_now(&owner, 500U);
    CHECK(companion_u5_cota_snapshot_publish_peer_facts(
        &owner, session, selection.transaction, manifest.manifest_sha256, wire, length, 500U));
    CHECK(companion_u5_cota_peer_facts_read_bound(&owner, &selection, &manifest, &image));
    CHECK(strcmp(image.hardware, "ESP32-S3") == 0 && strcmp(image.version, "s3-1.2.3") == 0);
    CHECK(image.security_counter == 9U && image.rollback_floor == 7U && image.valid &&
          image.confirmed);

    wire[4U] = COMPANION_U5_COTA_SNAPSHOT_VERSION_LEGACY;
    wire[5U] = 0U;
    CHECK(companion_u5_cota_snapshot_decode(wire, length, &decoded));
    wire[4U] = COMPANION_U5_COTA_SNAPSHOT_VERSION;
    wire[5U] = 0U;

    snapshot = (companion_u5_cota_snapshot_t){0};
    snapshot.flags =
        COMPANION_U5_COTA_SNAPSHOT_FLAG_VALID | COMPANION_U5_COTA_SNAPSHOT_FLAG_TRUST_PRESENT |
        COMPANION_U5_COTA_SNAPSHOT_FLAG_ACTIVE | COMPANION_U5_COTA_SNAPSHOT_FLAG_CANDIDATE_RUNNING;
    snapshot.candidate_running = true;
    snapshot.boot_slot = 0U;
    snapshot.trial_attempts = 1U;
    snapshot.security_counter = 12U;
    snapshot.rollback_floor = 9U;
    snapshot.trust_epoch = 4U;
    snapshot.active_transaction = selection.transaction;
    snapshot.observed_timestamp_ms = 2234U;
    fill(snapshot.image_sha256, sizeof(snapshot.image_sha256), 0xc0U);
    fill(snapshot.trust_sha256, sizeof(snapshot.trust_sha256), 0xd0U);
    fill(snapshot.active_package_sha256, sizeof(snapshot.active_package_sha256), 0xe0U);
    memcpy(snapshot.hardware, "ESP32-S3", sizeof("ESP32-S3"));
    memcpy(snapshot.version, "s3-candidate", sizeof("s3-candidate"));
    CHECK(companion_u5_cota_snapshot_validate(&snapshot));
    CHECK(companion_u5_cota_snapshot_encode(&snapshot, wire, sizeof(wire), &length));
    CHECK(companion_u5_cota_snapshot_decode(wire, length, &decoded));
    CHECK(decoded.candidate_running &&
          !((decoded.flags & COMPANION_U5_COTA_SNAPSHOT_FLAG_CONFIRMED) != 0U));
    companion_u5_cota_peer_facts_invalidate(&owner);
    CHECK(companion_u5_cota_snapshot_publish_peer_facts(
        &owner, session, selection.transaction, manifest.manifest_sha256, wire, length, 500U));
    CHECK(companion_u5_cota_peer_facts_read_bound(&owner, &selection, &manifest, &image));
    CHECK(image.candidate_running && !image.confirmed && image.valid);
    snapshot.flags &= (uint16_t)~COMPANION_U5_COTA_SNAPSHOT_FLAG_ACTIVE;
    snapshot.active_transaction = 0U;
    memset(snapshot.active_package_sha256, 0, sizeof(snapshot.active_package_sha256));
    CHECK(!companion_u5_cota_snapshot_validate(&snapshot));

    wire[10U] = 1U;
    CHECK(!companion_u5_cota_snapshot_decode(wire, length, &decoded));
    wire[10U] = 0U;
    wire[228U] = 1U;
    CHECK(!companion_u5_cota_snapshot_decode(wire, length, &decoded));
    wire[228U] = 0U;
    wire[6U] |= 0x80U;
    CHECK(!companion_u5_cota_snapshot_decode(wire, length, &decoded));

    snapshot = valid_snapshot();
    snapshot.flags |= COMPANION_U5_COTA_SNAPSHOT_FLAG_ACTIVE;
    CHECK(!companion_u5_cota_snapshot_validate(&snapshot));
    snapshot.active_transaction = 17U;
    fill(snapshot.active_package_sha256, sizeof(snapshot.active_package_sha256), 0xb0U);
    CHECK(companion_u5_cota_snapshot_validate(&snapshot));
    memset(snapshot.version, 'x', sizeof(snapshot.version));
    CHECK(!companion_u5_cota_snapshot_validate(&snapshot));

    puts("U5 COTA SNAPSHOT: codec, reserved fields, active-state and peer publication PASS");
    return 0;
}
