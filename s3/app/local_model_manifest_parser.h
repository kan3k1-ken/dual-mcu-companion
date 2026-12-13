#ifndef COMPANION_S3_LOCAL_MODEL_MANIFEST_PARSER_H
#define COMPANION_S3_LOCAL_MODEL_MANIFEST_PARSER_H

#include "local_model_provider.h"

#include <stdbool.h>
#include <stddef.h>

#define COMPANION_S3_MODEL_MANIFEST_MAX_JSON_BYTES (8192U)
#define COMPANION_S3_MODEL_ACTIVATION_MAX_JSON_BYTES (4096U)

/* Fixed-storage JSON readers for the two SD control records. They accept only
 * the schema fields owned by the model contract, reject duplicate/unknown
 * keys, and never allocate. The caller retains ownership of the input bytes. */
bool companion_s3_model_manifest_parse_json(const char *json, size_t json_bytes,
                                            companion_s3_model_manifest_t *manifest);
bool companion_s3_model_activation_parse_json(const char *json, size_t json_bytes,
                                              companion_s3_model_activation_evidence_t *evidence);

#endif
