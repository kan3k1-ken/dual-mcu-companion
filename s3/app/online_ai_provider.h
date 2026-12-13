#ifndef COMPANION_S3_ONLINE_AI_PROVIDER_H
#define COMPANION_S3_ONLINE_AI_PROVIDER_H

#include "companion_contracts.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_S3_ONLINE_AI_MODEL_ID_MAX (96U)
#define COMPANION_S3_ONLINE_AI_PROMPT_BYTES_MAX (512U)
#define COMPANION_S3_ONLINE_AI_REQUEST_BYTES_MAX (2048U)
#define COMPANION_S3_ONLINE_AI_RESPONSE_BYTES_MAX (8192U)
#define COMPANION_S3_ONLINE_AI_REPLY_BYTES_MAX (1024U)
#define COMPANION_S3_ONLINE_AI_STRUCTURED_CONTENT_BYTES_MAX                                        \
    (COMPANION_S3_ONLINE_AI_REPLY_BYTES_MAX + 128U)

typedef enum {
    COMPANION_S3_ONLINE_AI_REASON_OK = 0,
    COMPANION_S3_ONLINE_AI_REASON_INVALID_INPUT,
    COMPANION_S3_ONLINE_AI_REASON_AUTH_REQUIRED,
    COMPANION_S3_ONLINE_AI_REASON_OFFLINE_FALLBACK,
    COMPANION_S3_ONLINE_AI_REASON_TRANSPORT_FAILED,
    COMPANION_S3_ONLINE_AI_REASON_RESPONSE_INVALID,
    COMPANION_S3_ONLINE_AI_REASON_RESPONSE_TOO_LARGE,
    COMPANION_S3_ONLINE_AI_REASON_OUTPUT_TOO_LARGE,
    COMPANION_S3_ONLINE_AI_REASON_COUNT
} companion_s3_online_ai_reason_t;

/* The target owns the network implementation. No credential is retained here. */
typedef bool (*companion_s3_online_ai_transport_fn)(void *context, const char *path,
                                                    const uint8_t *request, size_t request_bytes,
                                                    uint8_t *response, size_t response_capacity,
                                                    size_t *response_bytes);

typedef struct {
    void *context;
    companion_s3_online_ai_transport_fn transport;
    const char *model_id;
    const char *endpoint_path;
} companion_s3_online_ai_config_t;

typedef struct {
    void *context;
    companion_s3_online_ai_transport_fn transport;
    char model_id[COMPANION_S3_ONLINE_AI_MODEL_ID_MAX + 1U];
    char endpoint_path[64U];
    /* The provider has one target-task owner. Keep its bounded HTTP workspaces
     * out of the FreeRTOS task stack; the response buffer alone is 8 KiB. */
    uint8_t request_workspace[COMPANION_S3_ONLINE_AI_REQUEST_BYTES_MAX];
    uint8_t response_workspace[COMPANION_S3_ONLINE_AI_RESPONSE_BYTES_MAX + 1U];
    char decoded_workspace[COMPANION_S3_ONLINE_AI_STRUCTURED_CONTENT_BYTES_MAX + 1U];
    bool initialized;
} companion_s3_online_ai_provider_t;

typedef struct {
    uint32_t request_id;
    bool network_online;
    bool authenticated;
    const char *prompt;
    size_t prompt_bytes;
    uint16_t max_output_tokens;
    uint32_t deadline_ms;
} companion_s3_online_ai_request_t;

typedef struct {
    bool accepted;
    companion_s3_online_ai_reason_t reason;
} companion_s3_online_ai_result_t;

typedef struct {
    bool valid;
    uint16_t text_bytes;
    char text[COMPANION_S3_ONLINE_AI_REPLY_BYTES_MAX + 1U];
    companion_intent_t intent;
    bool requires_u5_arbitration;
} companion_s3_online_ai_reply_t;

bool companion_s3_online_ai_provider_init(companion_s3_online_ai_provider_t *provider,
                                          const companion_s3_online_ai_config_t *config);

/* Sends one bounded UTF-8 conversation turn through the injected transport. */
companion_s3_online_ai_result_t
companion_s3_online_ai_provider_request(companion_s3_online_ai_provider_t *provider,
                                        const companion_s3_online_ai_request_t *request,
                                        companion_s3_online_ai_reply_t *reply);

#endif
