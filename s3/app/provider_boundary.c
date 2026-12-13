#include "provider_boundary.h"

#include <stddef.h>

static companion_s3_provider_result_t rejected(companion_s3_provider_reason_t reason) {
    return (companion_s3_provider_result_t){.accepted = false, .reason = reason};
}

static bool provider_output_matches(companion_s3_provider_kind_t provider,
                                    companion_s3_provider_output_t output) {
    switch (provider) {
    case COMPANION_S3_PROVIDER_LOCAL_MODEL:
        return output == COMPANION_S3_PROVIDER_OUTPUT_TEXT ||
               output == COMPANION_S3_PROVIDER_OUTPUT_VISION_EVENT ||
               output == COMPANION_S3_PROVIDER_OUTPUT_DECLARED_INTENT ||
               output == COMPANION_S3_PROVIDER_OUTPUT_ERROR;
    case COMPANION_S3_PROVIDER_ASR:
        return output == COMPANION_S3_PROVIDER_OUTPUT_TEXT ||
               output == COMPANION_S3_PROVIDER_OUTPUT_ERROR;
    case COMPANION_S3_PROVIDER_TTS:
        return output == COMPANION_S3_PROVIDER_OUTPUT_AUDIO ||
               output == COMPANION_S3_PROVIDER_OUTPUT_ERROR;
    case COMPANION_S3_PROVIDER_REMOTE:
        return output == COMPANION_S3_PROVIDER_OUTPUT_TEXT ||
               output == COMPANION_S3_PROVIDER_OUTPUT_AUDIO ||
               output == COMPANION_S3_PROVIDER_OUTPUT_VISION_EVENT ||
               output == COMPANION_S3_PROVIDER_OUTPUT_DECLARED_INTENT ||
               output == COMPANION_S3_PROVIDER_OUTPUT_ERROR;
    case COMPANION_S3_PROVIDER_COUNT:
    default:
        return false;
    }
}

static bool output_size_is_valid(const companion_s3_provider_request_t *request) {
    if (request == NULL || request->output_bytes == 0U ||
        request->output_bytes > COMPANION_S3_PROVIDER_OUTPUT_BYTES_MAX) {
        return false;
    }
    if (request->output == COMPANION_S3_PROVIDER_OUTPUT_TEXT) {
        return request->text_bytes != 0U &&
               request->text_bytes <= COMPANION_S3_PROVIDER_OUTPUT_BYTES_MAX &&
               request->output_bytes == request->text_bytes;
    }
    return request->text_bytes == 0U;
}

companion_s3_provider_result_t
companion_s3_provider_validate(const companion_s3_provider_request_t *request) {
    if (request == NULL || request->provider < COMPANION_S3_PROVIDER_LOCAL_MODEL ||
        request->provider >= COMPANION_S3_PROVIDER_COUNT ||
        request->availability < COMPANION_S3_PROVIDER_OFFLINE ||
        request->availability >= COMPANION_S3_PROVIDER_AVAILABILITY_COUNT ||
        request->output < COMPANION_S3_PROVIDER_OUTPUT_TEXT ||
        request->output >= COMPANION_S3_PROVIDER_OUTPUT_COUNT ||
        request->intent < COMPANION_INTENT_STOP || request->intent >= COMPANION_INTENT_COUNT ||
        !request->model_id_present || request->deadline_ms == 0U) {
        return rejected(COMPANION_S3_PROVIDER_INVALID_INPUT);
    }
    if (!request->high_load_exclusive) {
        return rejected(COMPANION_S3_PROVIDER_RESOURCE_CONFLICT);
    }
    if (!provider_output_matches(request->provider, request->output)) {
        return rejected(COMPANION_S3_PROVIDER_OUTPUT_INVALID);
    }
    if (request->output == COMPANION_S3_PROVIDER_OUTPUT_VISION_EVENT && !request->capture_used) {
        /* A vision event without a capture fact is not a typed provider result;
         * do not let a caller bypass the capture/mode boundary by labelling a
         * non-capture response as perception output. */
        return rejected(COMPANION_S3_PROVIDER_OUTPUT_INVALID);
    }
    if (request->capture_used && !request->capture_allowed) {
        return rejected(COMPANION_S3_PROVIDER_PRIVACY_REQUIRED);
    }
    if (request->provider == COMPANION_S3_PROVIDER_REMOTE &&
        request->availability != COMPANION_S3_PROVIDER_ONLINE) {
        return rejected(COMPANION_S3_PROVIDER_OFFLINE_FALLBACK);
    }
    if (!output_size_is_valid(request)) {
        return rejected(COMPANION_S3_PROVIDER_OUTPUT_INVALID);
    }
    return (companion_s3_provider_result_t){.accepted = true, .reason = COMPANION_S3_PROVIDER_OK};
}
