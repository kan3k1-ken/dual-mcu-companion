#include "cap_system_network_gate.h"
#include "wifi_credentials.h"

#include <assert.h>

int main(void) {
    companion_s3_wifi_link_state_t link;

    assert(!cap_system_network_facts_ready(false, 1U, 1U, 1U));
    assert(!cap_system_network_facts_ready(true, 0U, 1U, 1U));
    assert(!cap_system_network_facts_ready(true, 1U, 0U, 1U));
    assert(!cap_system_network_facts_ready(true, 1U, 1U, 0U));
    assert(cap_system_network_facts_ready(true, 1U, 1U, 1U));
    assert(!cap_system_network_facts_ready(false, 1U, 1U, 1U));
    assert(cap_system_network_facts_ready(true, 1U, 1U, 1U));

    companion_s3_wifi_link_state_init(&link);
    assert(!companion_s3_wifi_link_retries_exhausted(&link));
    for (uint8_t retry = 0U; retry < COMPANION_S3_WIFI_MAX_RETRIES; ++retry) {
        assert(!companion_s3_wifi_link_retries_exhausted(&link));
        assert(companion_s3_wifi_link_mark_disconnected(&link));
    }
    assert(companion_s3_wifi_link_retries_exhausted(&link));
    assert(link.retry_count == COMPANION_S3_WIFI_MAX_RETRIES);
    assert(companion_s3_wifi_link_mark_online(&link));
    assert(!companion_s3_wifi_link_retries_exhausted(&link));
    return 0;
}
