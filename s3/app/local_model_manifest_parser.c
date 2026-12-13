#include "local_model_manifest_parser.h"

#include <limits.h>
#include <stdint.h>
#include <string.h>

typedef struct {
    const char *data;
    size_t bytes;
    size_t position;
} parser_t;

static void skip_space(parser_t *parser) {
    if (parser == NULL) {
        return;
    }
    while (parser->position < parser->bytes) {
        const char value = parser->data[parser->position];
        if (value != ' ' && value != '\t' && value != '\r' && value != '\n') {
            break;
        }
        ++parser->position;
    }
}

static bool take(parser_t *parser, char expected) {
    if (parser == NULL) {
        return false;
    }
    skip_space(parser);
    if (parser->position >= parser->bytes || parser->data[parser->position] != expected) {
        return false;
    }
    ++parser->position;
    return true;
}

static bool copy_string(parser_t *parser, char *destination, size_t capacity) {
    size_t length = 0U;

    if (parser == NULL || destination == NULL || capacity == 0U || !take(parser, '"')) {
        return false;
    }
    while (parser->position < parser->bytes) {
        const unsigned char value = (unsigned char)parser->data[parser->position++];
        if (value == '"') {
            if (length >= capacity) {
                return false;
            }
            destination[length] = '\0';
            return true;
        }
        /* The manifest grammar is deliberately ASCII-only. Reject escapes and
         * control/non-ASCII bytes instead of attempting partial decoding. */
        if (value < 0x20U || value == '\\' || value >= 0x80U || length + 1U >= capacity) {
            return false;
        }
        destination[length++] = (char)value;
    }
    return false;
}

static bool read_u32(parser_t *parser, uint32_t *value) {
    uint32_t result = 0U;
    size_t digits = 0U;

    if (parser == NULL || value == NULL) {
        return false;
    }
    skip_space(parser);
    while (parser->position < parser->bytes) {
        const unsigned char digit = (unsigned char)parser->data[parser->position];
        if (digit < (unsigned char)'0' || digit > (unsigned char)'9') {
            break;
        }
        const uint32_t digit_value = (uint32_t)(digit - (unsigned char)'0');
        if (result > (UINT32_MAX - digit_value) / 10U) {
            return false;
        }
        result = result * 10U + digit_value;
        ++parser->position;
        ++digits;
    }
    if (digits == 0U) {
        return false;
    }
    *value = (uint32_t)result;
    return true;
}

static bool read_bool(parser_t *parser, bool *value) {
    size_t remaining;

    if (parser == NULL || value == NULL) {
        return false;
    }
    skip_space(parser);
    remaining = parser->bytes - parser->position;
    if (remaining >= 4U && memcmp(&parser->data[parser->position], "true", 4U) == 0) {
        parser->position += 4U;
        *value = true;
        return true;
    }
    if (remaining >= 5U && memcmp(&parser->data[parser->position], "false", 5U) == 0) {
        parser->position += 5U;
        *value = false;
        return true;
    }
    return false;
}

static int hex_value(unsigned char value) {
    if (value >= (unsigned char)'0' && value <= (unsigned char)'9') {
        return (int)(value - (unsigned char)'0');
    }
    if (value >= (unsigned char)'a' && value <= (unsigned char)'f') {
        return (int)(value - (unsigned char)'a') + 10;
    }
    if (value >= (unsigned char)'A' && value <= (unsigned char)'F') {
        return (int)(value - (unsigned char)'A') + 10;
    }
    return -1;
}

static bool read_hash(parser_t *parser, uint8_t *destination) {
    char encoded[(COMPANION_S3_MODEL_SHA256_BYTES * 2U) + 1U];
    size_t index;

    if (destination == NULL || !copy_string(parser, encoded, sizeof(encoded)) ||
        strlen(encoded) != COMPANION_S3_MODEL_SHA256_BYTES * 2U) {
        return false;
    }
    for (index = 0U; index < COMPANION_S3_MODEL_SHA256_BYTES; ++index) {
        const int high = hex_value((unsigned char)encoded[index * 2U]);
        const int low = hex_value((unsigned char)encoded[(index * 2U) + 1U]);
        if (high < 0 || low < 0) {
            return false;
        }
        destination[index] = (uint8_t)((high << 4) | low);
    }
    return true;
}

static bool read_key(parser_t *parser, char *key, size_t key_capacity) {
    return copy_string(parser, key, key_capacity) && take(parser, ':');
}

static bool read_enum_string(parser_t *parser, char *value, size_t capacity) {
    return copy_string(parser, value, capacity);
}

static bool read_languages(parser_t *parser, companion_s3_model_manifest_t *manifest) {
    if (parser == NULL || manifest == NULL || !take(parser, '[')) {
        return false;
    }
    skip_space(parser);
    if (parser->position < parser->bytes && parser->data[parser->position] == ']') {
        return false;
    }
    for (;;) {
        if (manifest->language_count >= COMPANION_S3_MODEL_MAX_LANGUAGES ||
            !copy_string(parser, manifest->languages[manifest->language_count],
                         sizeof(manifest->languages[0]))) {
            return false;
        }
        ++manifest->language_count;
        skip_space(parser);
        if (parser->position < parser->bytes && parser->data[parser->position] == ']') {
            ++parser->position;
            return true;
        }
        if (!take(parser, ',')) {
            return false;
        }
    }
}

static bool parse_manifest_value(parser_t *parser, const char *key,
                                 companion_s3_model_manifest_t *manifest) {
    if (strcmp(key, "model_id") == 0) {
        return copy_string(parser, manifest->model_id, sizeof(manifest->model_id));
    }
    if (strcmp(key, "provider") == 0) {
        return copy_string(parser, manifest->provider, sizeof(manifest->provider));
    }
    if (strcmp(key, "version") == 0) {
        return copy_string(parser, manifest->version, sizeof(manifest->version));
    }
    if (strcmp(key, "license") == 0) {
        return copy_string(parser, manifest->license, sizeof(manifest->license));
    }
    if (strcmp(key, "source_commit") == 0) {
        return copy_string(parser, manifest->source_commit, sizeof(manifest->source_commit));
    }
    if (strcmp(key, "artifact_path") == 0) {
        return copy_string(parser, manifest->artifact_path, sizeof(manifest->artifact_path));
    }
    if (strcmp(key, "artifact_sha256") == 0) {
        return read_hash(parser, manifest->artifact_sha256);
    }
    if (strcmp(key, "tokenizer_path") == 0) {
        manifest->tokenizer_present = true;
        return copy_string(parser, manifest->tokenizer_path, sizeof(manifest->tokenizer_path));
    }
    if (strcmp(key, "tokenizer_sha256") == 0) {
        manifest->tokenizer_present = true;
        return read_hash(parser, manifest->tokenizer_sha256);
    }
    if (strcmp(key, "format") == 0) {
        return copy_string(parser, manifest->format, sizeof(manifest->format));
    }
    if (strcmp(key, "target") == 0) {
        return copy_string(parser, manifest->target, sizeof(manifest->target));
    }
    if (strcmp(key, "flash_bytes") == 0) {
        return read_u32(parser, &manifest->flash_bytes);
    }
    if (strcmp(key, "psram_peak_bytes") == 0) {
        return read_u32(parser, &manifest->psram_peak_bytes);
    }
    if (strcmp(key, "heap_peak_bytes") == 0) {
        return read_u32(parser, &manifest->heap_peak_bytes);
    }
    if (strcmp(key, "load_strategy") == 0) {
        char value[16U];
        if (!read_enum_string(parser, value, sizeof(value))) {
            return false;
        }
        if (strcmp(value, "stream") == 0) {
            manifest->load_strategy = COMPANION_S3_MODEL_LOAD_STREAM;
        } else if (strcmp(value, "paged") == 0) {
            manifest->load_strategy = COMPANION_S3_MODEL_LOAD_PAGED;
        } else if (strcmp(value, "resident") == 0) {
            manifest->load_strategy = COMPANION_S3_MODEL_LOAD_RESIDENT;
        } else {
            return false;
        }
        return true;
    }
    if (strcmp(key, "max_context") == 0) {
        return read_u32(parser, &manifest->max_context);
    }
    if (strcmp(key, "max_output_tokens") == 0) {
        return read_u32(parser, &manifest->max_output_tokens);
    }
    if (strcmp(key, "language_set") == 0) {
        return read_languages(parser, manifest);
    }
    if (strcmp(key, "status") == 0) {
        char value[16U];
        if (!read_enum_string(parser, value, sizeof(value))) {
            return false;
        }
        if (strcmp(value, "candidate") == 0) {
            manifest->status = COMPANION_S3_MODEL_STATUS_CANDIDATE;
        } else if (strcmp(value, "validated") == 0) {
            manifest->status = COMPANION_S3_MODEL_STATUS_VALIDATED;
        } else if (strcmp(value, "disabled") == 0) {
            manifest->status = COMPANION_S3_MODEL_STATUS_DISABLED;
        } else {
            return false;
        }
        return true;
    }
    if (strcmp(key, "validated_run_id") == 0) {
        return copy_string(parser, manifest->validated_run_id, sizeof(manifest->validated_run_id));
    }
    return false;
}

static unsigned manifest_key_bit(const char *key) {
    static const char *const keys[] = {
        "model_id",          "provider",        "version",         "license",
        "source_commit",     "artifact_path",   "artifact_sha256", "tokenizer_path",
        "tokenizer_sha256",  "format",          "target",          "flash_bytes",
        "psram_peak_bytes",  "heap_peak_bytes", "load_strategy",   "max_context",
        "max_output_tokens", "language_set",    "status",          "validated_run_id",
    };
    size_t index;

    for (index = 0U; index < sizeof(keys) / sizeof(keys[0]); ++index) {
        if (strcmp(key, keys[index]) == 0) {
            return (unsigned)(1UL << index);
        }
    }
    return 0U;
}

bool companion_s3_model_manifest_parse_json(const char *json, size_t json_bytes,
                                            companion_s3_model_manifest_t *manifest) {
    parser_t parser;
    char key[32U];
    uint32_t seen = 0U;
    const uint32_t required = ((1UL << 7U) - 1UL) | (1UL << 9U) | (1UL << 10U) | (1UL << 11U) |
                              (1UL << 12U) | (1UL << 13U) | (1UL << 14U) | (1UL << 15U) |
                              (1UL << 16U) | (1UL << 17U) | (1UL << 18U);

    if (json == NULL || manifest == NULL || json_bytes == 0U ||
        json_bytes > COMPANION_S3_MODEL_MANIFEST_MAX_JSON_BYTES) {
        return false;
    }
    (void)memset(manifest, 0, sizeof(*manifest));
    parser = (parser_t){.data = json, .bytes = json_bytes, .position = 0U};
    if (!take(&parser, '{')) {
        return false;
    }
    skip_space(&parser);
    if (parser.position < parser.bytes && parser.data[parser.position] == '}') {
        return false;
    }
    for (;;) {
        unsigned bit;
        if (!read_key(&parser, key, sizeof(key)) || (bit = manifest_key_bit(key)) == 0U ||
            (seen & bit) != 0U || !parse_manifest_value(&parser, key, manifest)) {
            return false;
        }
        seen |= bit;
        skip_space(&parser);
        if (parser.position < parser.bytes && parser.data[parser.position] == '}') {
            ++parser.position;
            break;
        }
        if (!take(&parser, ',')) {
            return false;
        }
    }
    skip_space(&parser);
    return parser.position == parser.bytes && (seen & required) == required &&
           (manifest->status != COMPANION_S3_MODEL_STATUS_VALIDATED ||
            (seen & (1UL << 19U)) != 0U) &&
           ((manifest->tokenizer_present && (seen & (1UL << 7U)) != 0U &&
             (seen & (1UL << 8U)) != 0U) ||
            (!manifest->tokenizer_present && (seen & ((1UL << 7U) | (1UL << 8U))) == 0U)) &&
           companion_s3_model_manifest_validate(manifest, NULL).accepted;
}

static unsigned activation_key_bit(const char *key) {
    static const char *const keys[] = {
        "model_id",
        "version",
        "license",
        "source_commit",
        "artifact_path",
        "artifact_sha256",
        "artifact_bytes",
        "artifact_hash_verified",
        "tokenizer_present",
        "tokenizer_path",
        "tokenizer_sha256",
        "tokenizer_bytes",
        "tokenizer_hash_verified",
        "format",
        "target",
        "approval_authority",
        "evidence_run_id",
        "language_behavior_validated",
        "output_safety_validated",
        "resource_budget_validated",
        "measured_psram_peak_bytes",
        "measured_heap_peak_bytes",
        "measured_latency_ms",
    };
    size_t index;

    for (index = 0U; index < sizeof(keys) / sizeof(keys[0]); ++index) {
        if (strcmp(key, keys[index]) == 0) {
            return (unsigned)(1UL << index);
        }
    }
    return 0U;
}

static bool parse_activation_value(parser_t *parser, const char *key,
                                   companion_s3_model_activation_evidence_t *evidence) {
    if (strcmp(key, "model_id") == 0) {
        return copy_string(parser, evidence->model_id, sizeof(evidence->model_id));
    }
    if (strcmp(key, "version") == 0) {
        return copy_string(parser, evidence->version, sizeof(evidence->version));
    }
    if (strcmp(key, "license") == 0) {
        return copy_string(parser, evidence->license, sizeof(evidence->license));
    }
    if (strcmp(key, "source_commit") == 0) {
        return copy_string(parser, evidence->source_commit, sizeof(evidence->source_commit));
    }
    if (strcmp(key, "artifact_path") == 0) {
        return copy_string(parser, evidence->artifact_path, sizeof(evidence->artifact_path));
    }
    if (strcmp(key, "artifact_sha256") == 0) {
        return read_hash(parser, evidence->artifact_sha256);
    }
    if (strcmp(key, "artifact_bytes") == 0) {
        return read_u32(parser, &evidence->artifact_bytes);
    }
    if (strcmp(key, "artifact_hash_verified") == 0) {
        return read_bool(parser, &evidence->artifact_hash_verified);
    }
    if (strcmp(key, "tokenizer_present") == 0) {
        return read_bool(parser, &evidence->tokenizer_present);
    }
    if (strcmp(key, "tokenizer_path") == 0) {
        return copy_string(parser, evidence->tokenizer_path, sizeof(evidence->tokenizer_path));
    }
    if (strcmp(key, "tokenizer_sha256") == 0) {
        return read_hash(parser, evidence->tokenizer_sha256);
    }
    if (strcmp(key, "tokenizer_bytes") == 0) {
        return read_u32(parser, &evidence->tokenizer_bytes);
    }
    if (strcmp(key, "tokenizer_hash_verified") == 0) {
        return read_bool(parser, &evidence->tokenizer_hash_verified);
    }
    if (strcmp(key, "format") == 0) {
        return copy_string(parser, evidence->format, sizeof(evidence->format));
    }
    if (strcmp(key, "target") == 0) {
        return copy_string(parser, evidence->target, sizeof(evidence->target));
    }
    if (strcmp(key, "approval_authority") == 0) {
        char value[24U];
        if (!copy_string(parser, value, sizeof(value))) {
            return false;
        }
        if (strcmp(value, "signed-manifest") == 0) {
            evidence->approval_authority = COMPANION_S3_MODEL_APPROVAL_SIGNED_MANIFEST;
        } else if (strcmp(value, "administrator") == 0) {
            evidence->approval_authority = COMPANION_S3_MODEL_APPROVAL_ADMINISTRATOR;
        } else {
            return false;
        }
        return true;
    }
    if (strcmp(key, "evidence_run_id") == 0) {
        return copy_string(parser, evidence->evidence_run_id, sizeof(evidence->evidence_run_id));
    }
    if (strcmp(key, "language_behavior_validated") == 0) {
        return read_bool(parser, &evidence->language_behavior_validated);
    }
    if (strcmp(key, "output_safety_validated") == 0) {
        return read_bool(parser, &evidence->output_safety_validated);
    }
    if (strcmp(key, "resource_budget_validated") == 0) {
        return read_bool(parser, &evidence->resource_budget_validated);
    }
    if (strcmp(key, "measured_psram_peak_bytes") == 0) {
        return read_u32(parser, &evidence->measured_psram_peak_bytes);
    }
    if (strcmp(key, "measured_heap_peak_bytes") == 0) {
        return read_u32(parser, &evidence->measured_heap_peak_bytes);
    }
    if (strcmp(key, "measured_latency_ms") == 0) {
        return read_u32(parser, &evidence->measured_latency_ms);
    }
    return false;
}

bool companion_s3_model_activation_parse_json(const char *json, size_t json_bytes,
                                              companion_s3_model_activation_evidence_t *evidence) {
    parser_t parser;
    char key[40U];
    uint32_t seen = 0U;
    const uint32_t required = ((1UL << 9U) - 1UL) | (1UL << 13U) | (1UL << 14U) | (1UL << 15U) |
                              (1UL << 16U) | (1UL << 17U) | (1UL << 18U) | (1UL << 19U) |
                              (1UL << 20U) | (1UL << 21U) | (1UL << 22U);

    if (json == NULL || evidence == NULL || json_bytes == 0U ||
        json_bytes > COMPANION_S3_MODEL_ACTIVATION_MAX_JSON_BYTES) {
        return false;
    }
    (void)memset(evidence, 0, sizeof(*evidence));
    parser = (parser_t){.data = json, .bytes = json_bytes, .position = 0U};
    if (!take(&parser, '{')) {
        return false;
    }
    skip_space(&parser);
    if (parser.position < parser.bytes && parser.data[parser.position] == '}') {
        return false;
    }
    for (;;) {
        unsigned bit;
        if (!read_key(&parser, key, sizeof(key)) || (bit = activation_key_bit(key)) == 0U ||
            (seen & bit) != 0U || !parse_activation_value(&parser, key, evidence)) {
            return false;
        }
        seen |= bit;
        skip_space(&parser);
        if (parser.position < parser.bytes && parser.data[parser.position] == '}') {
            ++parser.position;
            break;
        }
        if (!take(&parser, ',')) {
            return false;
        }
    }
    skip_space(&parser);
    if (parser.position != parser.bytes || (seen & required) != required ||
        evidence->approval_authority <= COMPANION_S3_MODEL_APPROVAL_NONE ||
        evidence->approval_authority >= COMPANION_S3_MODEL_APPROVAL_COUNT ||
        evidence->evidence_run_id[0] == '\0' || !evidence->artifact_hash_verified ||
        !evidence->language_behavior_validated || !evidence->output_safety_validated ||
        !evidence->resource_budget_validated || evidence->measured_latency_ms == 0U) {
        return false;
    }
    if (evidence->tokenizer_present) {
        return (seen & (1UL << 9U)) != 0U && (seen & (1UL << 10U)) != 0U &&
               (seen & (1UL << 11U)) != 0U && (seen & (1UL << 12U)) != 0U &&
               evidence->tokenizer_path[0] != '\0' && evidence->tokenizer_hash_verified;
    }
    return (seen & ((1UL << 9U) | (1UL << 10U) | (1UL << 11U) | (1UL << 12U))) == 0U;
}
