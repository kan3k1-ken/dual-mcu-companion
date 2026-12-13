#include "ble_provisioning_target.h"

bool companion_s3_ble_provisioning_target_init(companion_s3_ble_provisioning_target_t *target,
                                               companion_s3_ble_provisioning_owner_t *owner) {
    if (target == NULL || owner == NULL || !owner->initialized) {
        return false;
    }
    *target = (companion_s3_ble_provisioning_target_t){
        .owner = owner,
        .initialized = true,
    };
    return true;
}

bool companion_s3_ble_provisioning_target_receive_authenticated_write(
    companion_s3_ble_provisioning_target_t *target, uint32_t peer_id, uint32_t received_at_ms,
    const uint8_t *body, size_t body_length) {
    return target != NULL && target->initialized && target->owner != NULL &&
           companion_s3_ble_provisioning_owner_receive_write(target->owner, peer_id, received_at_ms,
                                                             body, body_length);
}

bool companion_s3_ble_provisioning_target_step(companion_s3_ble_provisioning_target_t *target,
                                               uint32_t now_ms) {
    return target != NULL && target->initialized && target->owner != NULL &&
           companion_s3_ble_provisioning_owner_step(target->owner, now_ms);
}
