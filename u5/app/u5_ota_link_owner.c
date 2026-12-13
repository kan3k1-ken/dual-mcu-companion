#include "u5_ota_link_owner.h"

#include <stddef.h>

static void latch_fault(companion_u5_ota_link_owner_t *owner) {
    owner->state = COMPANION_U5_OTA_LINK_FAULT;
    if (owner->fault_count != UINT32_MAX)
        owner->fault_count++;
}

static bool advance_generation(companion_u5_ota_link_owner_t *owner) {
    if (owner->generation == UINT32_MAX) {
        latch_fault(owner);
        return false;
    }
    owner->generation++;
    return true;
}

void companion_u5_ota_link_owner_init(companion_u5_ota_link_owner_t *owner) {
    if (owner == NULL)
        return;
    *owner = (companion_u5_ota_link_owner_t){.state = COMPANION_U5_OTA_LINK_APPLICATION};
}

bool companion_u5_ota_link_owner_request_entry(companion_u5_ota_link_owner_t *owner,
                                               bool request_authorized, bool application_quiesced,
                                               bool motion_safe, uint32_t now_ms,
                                               uint32_t inactivity_timeout_ms) {
    if (owner == NULL || owner->state != COMPANION_U5_OTA_LINK_APPLICATION || !request_authorized ||
        !application_quiesced || !motion_safe || inactivity_timeout_ms == 0U ||
        inactivity_timeout_ms > COMPANION_U5_OTA_LINK_MAX_INACTIVITY_MS)
        return false;
    if (!advance_generation(owner))
        return false;
    owner->state = COMPANION_U5_OTA_LINK_DRAIN_TO_OTA;
    owner->last_activity_ms = now_ms;
    owner->inactivity_timeout_ms = inactivity_timeout_ms;
    return true;
}

bool companion_u5_ota_link_owner_confirm_drained(companion_u5_ota_link_owner_t *owner,
                                                 uint32_t generation) {
    if (owner == NULL || generation != owner->generation)
        return false;
    if (owner->state == COMPANION_U5_OTA_LINK_DRAIN_TO_OTA) {
        owner->state = COMPANION_U5_OTA_LINK_OTA;
        return true;
    }
    if (owner->state == COMPANION_U5_OTA_LINK_DRAIN_TO_APPLICATION) {
        owner->state = COMPANION_U5_OTA_LINK_APPLICATION;
        owner->inactivity_timeout_ms = 0U;
        return true;
    }
    return false;
}

bool companion_u5_ota_link_owner_request_exit(companion_u5_ota_link_owner_t *owner,
                                              uint32_t now_ms) {
    if (owner == NULL || owner->state != COMPANION_U5_OTA_LINK_OTA)
        return false;
    owner->state = COMPANION_U5_OTA_LINK_DRAIN_TO_APPLICATION;
    owner->last_activity_ms = now_ms;
    return true;
}

void companion_u5_ota_link_owner_record_activity(companion_u5_ota_link_owner_t *owner,
                                                 uint32_t now_ms) {
    if (owner != NULL && owner->state == COMPANION_U5_OTA_LINK_OTA)
        owner->last_activity_ms = now_ms;
}

void companion_u5_ota_link_owner_record_uart_fault(companion_u5_ota_link_owner_t *owner) {
    if (owner != NULL)
        latch_fault(owner);
}

bool companion_u5_ota_link_owner_poll(companion_u5_ota_link_owner_t *owner, uint32_t now_ms) {
    if (owner == NULL || (owner->state != COMPANION_U5_OTA_LINK_OTA &&
                          owner->state != COMPANION_U5_OTA_LINK_DRAIN_TO_OTA &&
                          owner->state != COMPANION_U5_OTA_LINK_DRAIN_TO_APPLICATION))
        return false;
    if ((now_ms - owner->last_activity_ms) < owner->inactivity_timeout_ms)
        return false;
    latch_fault(owner);
    return true;
}

bool companion_u5_ota_link_owner_request_recovery(companion_u5_ota_link_owner_t *owner,
                                                  bool request_authorized, bool motion_safe,
                                                  uint32_t now_ms) {
    if (owner == NULL || owner->state != COMPANION_U5_OTA_LINK_FAULT || !request_authorized ||
        !motion_safe || !advance_generation(owner))
        return false;
    owner->state = COMPANION_U5_OTA_LINK_DRAIN_TO_APPLICATION;
    owner->last_activity_ms = now_ms;
    owner->inactivity_timeout_ms = COMPANION_U5_OTA_LINK_MAX_INACTIVITY_MS;
    return true;
}

companion_u5_ota_link_route_t
companion_u5_ota_link_owner_route(const companion_u5_ota_link_owner_t *owner) {
    if (owner == NULL)
        return COMPANION_U5_OTA_ROUTE_DROP;
    if (owner->state == COMPANION_U5_OTA_LINK_APPLICATION)
        return COMPANION_U5_OTA_ROUTE_APPLICATION;
    if (owner->state == COMPANION_U5_OTA_LINK_OTA)
        return COMPANION_U5_OTA_ROUTE_OTA;
    return COMPANION_U5_OTA_ROUTE_DROP;
}
