#ifndef U5_OTA_LINK_OWNER_H
#define U5_OTA_LINK_OWNER_H

#include <stdbool.h>
#include <stdint.h>

#define COMPANION_U5_OTA_LINK_MAX_INACTIVITY_MS 60000UL

typedef enum {
    COMPANION_U5_OTA_LINK_APPLICATION = 0,
    COMPANION_U5_OTA_LINK_DRAIN_TO_OTA,
    COMPANION_U5_OTA_LINK_OTA,
    COMPANION_U5_OTA_LINK_DRAIN_TO_APPLICATION,
    COMPANION_U5_OTA_LINK_FAULT
} companion_u5_ota_link_state_t;

typedef enum {
    COMPANION_U5_OTA_ROUTE_DROP = 0,
    COMPANION_U5_OTA_ROUTE_APPLICATION,
    COMPANION_U5_OTA_ROUTE_OTA
} companion_u5_ota_link_route_t;

typedef struct {
    companion_u5_ota_link_state_t state;
    uint32_t generation;
    uint32_t last_activity_ms;
    uint32_t inactivity_timeout_ms;
    uint32_t fault_count;
} companion_u5_ota_link_owner_t;

void companion_u5_ota_link_owner_init(companion_u5_ota_link_owner_t *owner);
bool companion_u5_ota_link_owner_request_entry(companion_u5_ota_link_owner_t *owner,
                                               bool request_authorized, bool application_quiesced,
                                               bool motion_safe, uint32_t now_ms,
                                               uint32_t inactivity_timeout_ms);
bool companion_u5_ota_link_owner_confirm_drained(companion_u5_ota_link_owner_t *owner,
                                                 uint32_t generation);
bool companion_u5_ota_link_owner_request_exit(companion_u5_ota_link_owner_t *owner,
                                              uint32_t now_ms);
void companion_u5_ota_link_owner_record_activity(companion_u5_ota_link_owner_t *owner,
                                                 uint32_t now_ms);
void companion_u5_ota_link_owner_record_uart_fault(companion_u5_ota_link_owner_t *owner);
bool companion_u5_ota_link_owner_poll(companion_u5_ota_link_owner_t *owner, uint32_t now_ms);
bool companion_u5_ota_link_owner_request_recovery(companion_u5_ota_link_owner_t *owner,
                                                  bool request_authorized, bool motion_safe,
                                                  uint32_t now_ms);
companion_u5_ota_link_route_t
companion_u5_ota_link_owner_route(const companion_u5_ota_link_owner_t *owner);

#endif
