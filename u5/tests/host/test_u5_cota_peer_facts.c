#include "u5_cota_peer_facts.h"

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

int main(void) {
    companion_u5_cota_peer_facts_owner_t owner = {0};
    companion_u5_cota_image_facts_t image = {0};
    companion_u5_cota_image_facts_t readback = {0};
    companion_u5_cota_manifest_t manifest = {0};
    u5_cota_admit_selection_t selection = {0};
    uint8_t session[COMPANION_U5_COTA_PEER_FACTS_SESSION_BYTES];
    uint8_t manifest_hash[COMPANION_U5_COTA_HASH_BYTES];

    fill(session, sizeof(session), 0x20U);
    fill(manifest_hash, sizeof(manifest_hash), 0x40U);
    memcpy(manifest.manifest_sha256, manifest_hash, sizeof(manifest_hash));
    selection.transaction = 0x1234U;
    memcpy(image.hardware, "ESP32-S3", sizeof("ESP32-S3"));
    memcpy(image.version, "s3-4.5.6", sizeof("s3-4.5.6"));
    fill(image.image_hash, sizeof(image.image_hash), 0x80U);
    image.security_counter = 5U;
    image.rollback_floor = 4U;
    image.confirmed = true;
    image.valid = true;
    CHECK(!companion_u5_cota_peer_facts_publish(&owner, session, selection.transaction,
                                                manifest_hash, &image, 100U, true, true));

    CHECK(companion_u5_cota_peer_facts_init(&owner));
    CHECK(!companion_u5_cota_peer_facts_set_active_session(&owner, NULL));
    CHECK(companion_u5_cota_peer_facts_set_active_session(&owner, session));
    companion_u5_cota_peer_facts_set_now(&owner, 100U);
    CHECK(!companion_u5_cota_peer_facts_publish(&owner, session, selection.transaction,
                                                manifest_hash, &image, 100U, false, true));
    CHECK(!companion_u5_cota_peer_facts_publish(&owner, session, selection.transaction,
                                                manifest_hash, &image, 100U, true, false));
    CHECK(companion_u5_cota_peer_facts_publish(&owner, session, selection.transaction,
                                               manifest_hash, &image, 100U, true, true));
    CHECK(companion_u5_cota_peer_facts_read_bound(&owner, &selection, &manifest, &readback));
    CHECK(memcmp(&readback, &image, sizeof(image)) == 0);

    companion_u5_cota_peer_facts_set_now(&owner, 5100U);
    CHECK(companion_u5_cota_peer_facts_read_bound(&owner, &selection, &manifest, &readback));
    companion_u5_cota_peer_facts_set_now(&owner, 5101U);
    CHECK(!companion_u5_cota_peer_facts_read_bound(&owner, &selection, &manifest, &readback));
    companion_u5_cota_peer_facts_set_now(&owner, 100U);
    CHECK(companion_u5_cota_peer_facts_read_bound(&owner, &selection, &manifest, &readback));

    {
        uint8_t other_session[sizeof(session)];
        fill(other_session, sizeof(other_session), 0xa0U);
        CHECK(companion_u5_cota_peer_facts_set_active_session(&owner, other_session));
        CHECK(!companion_u5_cota_peer_facts_read_bound(&owner, &selection, &manifest, &readback));
        CHECK(companion_u5_cota_peer_facts_set_active_session(&owner, session));
        CHECK(!companion_u5_cota_peer_facts_read_bound(&owner, &selection, &manifest, &readback));
    }

    CHECK(companion_u5_cota_peer_facts_set_active_session(&owner, session));
    companion_u5_cota_peer_facts_set_now(&owner, 1000U);
    CHECK(companion_u5_cota_peer_facts_publish(&owner, session, selection.transaction,
                                               manifest_hash, &image, 1000U, true, true));
    companion_u5_cota_peer_facts_set_now(&owner, 999U);
    CHECK(!companion_u5_cota_peer_facts_read_bound(&owner, &selection, &manifest, &readback));
    companion_u5_cota_peer_facts_set_now(&owner, 1000U);

    selection.transaction++;
    CHECK(!companion_u5_cota_peer_facts_read_bound(&owner, &selection, &manifest, &readback));
    selection.transaction--;
    manifest.manifest_sha256[0] ^= 1U;
    CHECK(!companion_u5_cota_peer_facts_read_bound(&owner, &selection, &manifest, &readback));
    manifest.manifest_sha256[0] ^= 1U;
    CHECK(companion_u5_cota_peer_facts_publish(&owner, session, selection.transaction,
                                               manifest_hash, &image, 1000U, true, true));
    image.image_hash[0] ^= 1U;
    CHECK(!companion_u5_cota_peer_facts_publish(&owner, session, selection.transaction,
                                                manifest_hash, &image, 100U, true, true));
    companion_u5_cota_peer_facts_invalidate(&owner);
    CHECK(!companion_u5_cota_peer_facts_read_bound(&owner, &selection, &manifest, &readback));
    return 0;
}
