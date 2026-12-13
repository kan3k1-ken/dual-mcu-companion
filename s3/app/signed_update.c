#include "signed_update.h"

#include <stddef.h>

static companion_update_result_t rejected(companion_update_reason_t reason) {
    return (companion_update_result_t){.accepted = false, .reason = reason};
}

companion_update_result_t companion_update_validate(const companion_update_manifest_t *manifest) {
    if (manifest == NULL || manifest->target < COMPANION_UPDATE_TARGET_S3 ||
        manifest->target >= COMPANION_UPDATE_TARGET_COUNT ||
        manifest->transport < COMPANION_UPDATE_TRANSPORT_LAN ||
        manifest->transport >= COMPANION_UPDATE_TRANSPORT_COUNT) {
        return rejected(COMPANION_UPDATE_REASON_INVALID_INPUT);
    }
    if (manifest->payload_bytes == 0U ||
        manifest->payload_bytes > COMPANION_UPDATE_MAX_PAYLOAD_BYTES) {
        return rejected(COMPANION_UPDATE_REASON_SIZE_INVALID);
    }
    if (manifest->package_version <= manifest->current_version) {
        return rejected(COMPANION_UPDATE_REASON_VERSION_INVALID);
    }
    if (!manifest->signature_present || !manifest->signature_valid) {
        return rejected(COMPANION_UPDATE_REASON_SIGNATURE_INVALID);
    }
    if (!manifest->hash_valid) {
        return rejected(COMPANION_UPDATE_REASON_HASH_INVALID);
    }
    if (!manifest->rollback_metadata_present) {
        return rejected(COMPANION_UPDATE_REASON_RECOVERY_METADATA_MISSING);
    }
    if (!manifest->transport_authenticated) {
        return rejected(COMPANION_UPDATE_REASON_AUTH_REQUIRED);
    }
    if (manifest->transport == COMPANION_UPDATE_TRANSPORT_PUBLIC_INTERNET) {
        return rejected(COMPANION_UPDATE_REASON_TRANSPORT_REJECTED);
    }
    return (companion_update_result_t){.accepted = true, .reason = COMPANION_UPDATE_REASON_OK};
}
