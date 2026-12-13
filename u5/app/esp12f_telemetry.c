#include "esp12f_telemetry.h"
#include <stddef.h>
companion_esp12f_result_t companion_esp12f_admit(const companion_esp12f_request_t *request) {
    if (request == NULL || request->kind >= COMPANION_ESP12F_KIND_COUNT)
        return (companion_esp12f_result_t){false, COMPANION_ESP12F_REASON_INVALID_INPUT};
    if (request->kind == COMPANION_ESP12F_ACTION_REQUEST)
        return (companion_esp12f_result_t){false, COMPANION_ESP12F_REASON_ACTION_FORBIDDEN};
    if (!request->authenticated)
        return (companion_esp12f_result_t){false, COMPANION_ESP12F_REASON_AUTH_REQUIRED};
    if (request->payload_bytes == 0U || request->payload_bytes > COMPANION_ESP12F_MAX_PAYLOAD_BYTES)
        return (companion_esp12f_result_t){false, COMPANION_ESP12F_REASON_PAYLOAD_INVALID};
    return (companion_esp12f_result_t){true, COMPANION_ESP12F_REASON_OK};
}
