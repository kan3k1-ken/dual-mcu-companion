#ifndef COMPANION_S3_COTA_TRUST_NVS_H
#define COMPANION_S3_COTA_TRUST_NVS_H

#include "cota_trust.h"
#include "nvs.h"

#define COMPANION_COTA_TRUST_RECORD_BYTES                                                          \
    (24U + COMPANION_COTA_TRUST_BYTES + COMPANION_COTA_ROTATION_BYTES)

typedef enum {
    COMPANION_COTA_TRUST_IDLE = 0,
    COMPANION_COTA_TRUST_PREPARED,
    COMPANION_COTA_TRUST_APPLIED
} companion_cota_trust_phase_t;

typedef struct {
    companion_cota_trust_phase_t phase;
    uint32_t generation, policy_epoch, target_epoch;
    uint8_t policy_sha256[32], target_sha256[32], capsule_sha256[32];
} companion_cota_trust_status_t;

/* The live OTA owner supplies current administrator, power, firmware-idle and
 * authenticated peer facts for these exact identities. PREPARED needs peer
 * admission; IDLE after APPLIED needs the peer's durable target. A same-state
 * retry still checks the gate. Never use a client Boolean or reenter the store. */
typedef bool (*companion_cota_trust_gate_fn)(void *context,
                                             const companion_cota_trust_status_t *before,
                                             const companion_cota_trust_status_t *after);

typedef struct {
    companion_cota_trust_status_t status;
    companion_cota_trust_t base, target;
    size_t bytes, policy_bytes, capsule_bytes;
} companion_cota_trust_record_t;

typedef struct {
    companion_cota_trust_record_t records[2], candidate;
    uint8_t raw[2][COMPANION_COTA_TRUST_RECORD_BYTES];
    uint8_t pending[COMPANION_COTA_TRUST_RECORD_BYTES];
    companion_cota_trust_workspace_t workspace;
    companion_cota_trust_gate_fn gate;
    void *context;
    nvs_handle_t handle;
    esp_err_t last_sdk_error; /* Diagnostic only; no authority or persistence. */
    char environment[12];
    uint8_t active;
    bool has_handle, writable, ready;
} companion_cota_trust_nvs_t;

/* Zero-initialize before open; one task exclusively owns this object/namespace.
 * Buffers may use PSRAM, but the task stack must satisfy NVS internal-RAM rules.
 * Platform boot must already initialize encrypted NVS. Both records must have
 * been provisioned through trusted maintenance; open never creates or repairs
 * them. Missing/corrupt history fails closed. CRC is not key authentication.
 * Public inputs/outputs must not alias this object's private working storage. */
bool companion_cota_trust_nvs_open(companion_cota_trust_nvs_t *store, const char *environment,
                                   companion_cota_trust_gate_fn gate, void *context);
void companion_cota_trust_nvs_close(companion_cota_trust_nvs_t *store);
bool companion_cota_trust_nvs_status(const companion_cota_trust_nvs_t *store,
                                     companion_cota_trust_status_t *out);
/* Re-read both protected records and compare with the validated owner state. */
bool companion_cota_trust_nvs_readback(companion_cota_trust_nvs_t *store,
                                       companion_cota_trust_status_t *out);
/* Copy only the effective protected policy (target after APPLIED). This is a
 * local storage read, never permission to admit a peer or mutate Trust. */
bool companion_cota_trust_nvs_policy(const companion_cota_trust_nvs_t *store,
                                     companion_cota_trust_t *out);
/* Retrieve the exact retained capsule for peer recovery after restart. */
bool companion_cota_trust_nvs_capsule(const companion_cota_trust_nvs_t *store, uint8_t *out,
                                      size_t capacity, size_t *bytes);
bool companion_cota_trust_nvs_prepare(companion_cota_trust_nvs_t *store, const uint8_t *capsule,
                                      size_t bytes);
bool companion_cota_trust_nvs_apply(companion_cota_trust_nvs_t *store,
                                    const uint8_t capsule_sha256[32]);
bool companion_cota_trust_nvs_finish(companion_cota_trust_nvs_t *store,
                                     const uint8_t capsule_sha256[32]);
/* Admission stays closed until the pair rotation is terminal (IDLE). */
bool companion_cota_trust_nvs_bind(const companion_cota_trust_nvs_t *store,
                                   companion_cota_policy_t *policy);

#endif
