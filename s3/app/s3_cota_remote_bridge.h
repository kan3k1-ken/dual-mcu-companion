#ifndef S3_COTA_REMOTE_BRIDGE_H
#define S3_COTA_REMOTE_BRIDGE_H

#include "s3_cota_pair_auth.h"
#include <stdbool.h>
#include <stddef.h>

#define S3_COTA_REMOTE_BODY_BYTES 4096U
#define S3_COTA_REMOTE_JSON_BYTES 8192U
#define S3_COTA_REMOTE_URL_BYTES 192U
#define S3_COTA_REMOTE_RESPONSE_BYTES 8192U
#define S3_COTA_REMOTE_REPLY_BYTES 12288U

typedef struct {
    const char *name;
    const char *value;
} s3_cota_remote_header_t;
typedef struct {
    const char *id, *method, *path;
    s3_cota_remote_header_t headers[5];
    size_t header_count;
    const uint8_t *body;
    size_t body_bytes;
} s3_cota_remote_request_t;
typedef int (*s3_cota_remote_execute_t)(void *context, const s3_cota_remote_request_t *request,
                                        char *response, size_t capacity, size_t *used);
typedef struct {
    char last_id[33];
    uint8_t last_digest[32];
    char reply[S3_COTA_REMOTE_REPLY_BYTES];
    size_t reply_bytes;
    uint8_t body[S3_COTA_REMOTE_BODY_BYTES];
    char response[S3_COTA_REMOTE_RESPONSE_BYTES + 1U];
} s3_cota_remote_state_t;

bool s3_cota_remote_endpoint_valid(const char *url, const char *nonce_hex);
bool s3_cota_remote_token(const s3_cota_pair_record_t *pair, const char *url, const char *nonce_hex,
                          char token_hex[65]);
bool s3_cota_remote_id_valid(const char *id);
bool s3_cota_remote_route_allowed(const char *method, const char *path, size_t body_bytes);
bool s3_cota_remote_header_allowed(const char *name, const char *value);
bool s3_cota_remote_package_pull_requested(const s3_cota_remote_request_t *request);
/* One bounded command, one effect attempt. Identical retry only replays result.
 * The host never redispatches a completed/uncertain command or crosses boots. */
bool s3_cota_remote_execute(s3_cota_remote_state_t *state, const char *json, size_t length,
                            s3_cota_remote_execute_t execute, void *context);

#endif
