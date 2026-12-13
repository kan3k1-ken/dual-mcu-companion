#ifndef COMPANION_S3_COTA_PACKAGE_H
#define COMPANION_S3_COTA_PACKAGE_H
#include "cota_crypto.h"
#include "mbedtls/sha256.h"

#define COMPANION_COTA_VERIFY_STEP_BYTES 4096U

struct companion_cota_successor_anchor;

typedef struct {
    uint8_t id[32], id_bytes;
    uint8_t public_key[65];
    bool enabled;
} companion_cota_key_t;
typedef struct {
    char environment[12], channel[12];
    char hardware[2][65], current_version[2][65];
    uint32_t rollback_floor[2];
    companion_cota_key_t keys[2];
} companion_cota_policy_t;
typedef struct {
    char hardware[65], from_version[65], to_version[65];
    uint32_t security_counter, offset, bytes;
    uint8_t sha256[32];
} companion_cota_image_t;
typedef struct {
    char release_id[65];
    companion_cota_image_t images[2];
    uint8_t manifest_sha256[32];
} companion_cota_manifest_t;
typedef struct {
    uint8_t envelope[4096], payload[4096], sig_structure[4200];
} companion_cota_workspace_t;
typedef enum {
    COMPANION_COTA_OK = 0,
    COMPANION_COTA_INVALID_INPUT,
    COMPANION_COTA_READ_FAILED,
    COMPANION_COTA_BAD_HEADER,
    COMPANION_COTA_BAD_CBOR,
    COMPANION_COTA_KEY_REJECTED,
    COMPANION_COTA_SIGNATURE_REJECTED,
    COMPANION_COTA_POLICY_REJECTED,
    COMPANION_COTA_IMAGE_REJECTED,
    COMPANION_COTA_PACKAGE_HASH_REJECTED
} companion_cota_result_t;

typedef struct {
    companion_cota_read_fn read;
    void *context;
    companion_cota_workspace_t *workspace;
    companion_cota_manifest_t candidate;
    mbedtls_sha256_context outer_hash, image_hash[2];
    uint8_t expected_outer_sha256[32];
    uint32_t total, checked, envelope_end;
    bool check_outer, active;
} companion_cota_package_verifier_t;

/* Zero-initialize verifier. Begin parses at most the fixed 8 KiB header and
 * checks COSE/policy; each later step reads and hashes at most STEP_BYTES.
 * The manifest is published only after the complete outer/image hashes and
 * both padding regions match. Caller retains one immutable file/workspace and
 * serializes all calls; cancellation frees the SHA contexts. */
companion_cota_result_t companion_cota_package_verifier_begin(
    companion_cota_package_verifier_t *verifier, companion_cota_read_fn read, void *context,
    uint32_t package_bytes, const uint8_t expected_outer_sha256[32],
    const companion_cota_policy_t *policy, companion_cota_workspace_t *workspace);
/* Anchor and outer digest are mandatory. The measured anchor is consumed
 * during the signed metadata check and is not retained by the verifier. */
companion_cota_result_t companion_cota_successor_package_verifier_begin(
    companion_cota_package_verifier_t *verifier, companion_cota_read_fn read, void *context,
    uint32_t package_bytes, const uint8_t expected_outer_sha256[32],
    const companion_cota_policy_t *policy, const struct companion_cota_successor_anchor *anchor,
    companion_cota_workspace_t *workspace);
companion_cota_result_t
companion_cota_package_verifier_step(companion_cota_package_verifier_t *verifier, bool *complete,
                                     companion_cota_manifest_t *manifest);
void companion_cota_package_verifier_abort(companion_cota_package_verifier_t *verifier);

/* Policy comes from trusted local slots/state, not the package. Reader supplies
 * one immutable staged artifact with exact reads. Workspace is caller-owned;
 * serialize use and do not place it on a small HTTP task stack. On failure the
 * output manifest remains unchanged. Success proves container/signature/hash
 * conformance, not MCUboot/ESP bootability or authorization to install. */
companion_cota_result_t companion_cota_package_verify(companion_cota_read_fn read, void *context,
                                                      uint32_t package_bytes,
                                                      const companion_cota_policy_t *policy,
                                                      companion_cota_workspace_t *workspace,
                                                      companion_cota_manifest_t *manifest);
#endif
