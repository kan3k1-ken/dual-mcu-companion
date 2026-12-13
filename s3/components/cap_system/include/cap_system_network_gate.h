#ifndef CAP_SYSTEM_NETWORK_GATE_H
#define CAP_SYSTEM_NETWORK_GATE_H

#include <stdbool.h>
#include <stdint.h>

static inline bool cap_system_network_facts_ready(bool associated, uint32_t station_ip,
                                                  uint32_t gateway, uint32_t dns_server) {
    return associated && station_ip != 0U && gateway != 0U && dns_server != 0U;
}

#endif
