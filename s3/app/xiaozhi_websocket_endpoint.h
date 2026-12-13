#ifndef COMPANION_S3_XIAOZHI_WEBSOCKET_ENDPOINT_H
#define COMPANION_S3_XIAOZHI_WEBSOCKET_ENDPOINT_H

#include <stdbool.h>
#include <stdint.h>

#define COMPANION_S3_XIAOZHI_HOST_MAX 192U
#define COMPANION_S3_XIAOZHI_PATH_MAX 255U
#define COMPANION_S3_XIAOZHI_DEFAULT_PORT 443U

typedef struct {
    char host[COMPANION_S3_XIAOZHI_HOST_MAX + 1U];
    char path[COMPANION_S3_XIAOZHI_PATH_MAX + 1U];
    uint16_t port;
} companion_s3_xiaozhi_endpoint_t;

/* Parses the constrained endpoint subset used by the S3 target. Only
 * wss://hostname[:port][/path][?query] is admitted. This intentionally
 * rejects user-info and IPv6 literals until their security-relevant parsing
 * has dedicated vectors. */
bool companion_s3_xiaozhi_endpoint_parse(const char *endpoint_url,
                                         companion_s3_xiaozhi_endpoint_t *endpoint);

#endif
