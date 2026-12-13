#include "cota_trust_nvs.h"
#include "mbedtls/sha256.h"
#include "sdkconfig.h"
#include <string.h>

static const char *const namespace_name = "cota_trust";
static const char *const record_keys[2] = {"policy0", "policy1"};

static uint32_t le32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8U | (uint32_t)p[2] << 16U | (uint32_t)p[3] << 24U;
}
static void put32(uint8_t *p, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) {
        p[i] = (uint8_t)(value >> (8U * i));
    }
}
static uint32_t crc32(const uint8_t *p, size_t bytes) {
    uint32_t crc = UINT32_MAX;
    for (size_t i = 0; i < bytes; ++i) {
        crc ^= p[i];
        for (unsigned bit = 0; bit < 8; ++bit) {
            crc = (crc >> 1U) ^ ((crc & 1U) != 0U ? UINT32_C(0xedb88320) : 0U);
        }
    }
    return ~crc;
}
static bool decode_record(companion_cota_trust_nvs_t *store, const uint8_t *raw, size_t bytes,
                          companion_cota_trust_record_t *record) {
    if (bytes < 24U || bytes > COMPANION_COTA_TRUST_RECORD_BYTES || memcmp(raw, "CTP1", 4U) != 0 ||
        raw[4] > COMPANION_COTA_TRUST_APPLIED || raw[5] != 0U || raw[6] != 0U || raw[7] != 0U ||
        le32(raw + bytes - 4U) != crc32(raw, bytes - 4U)) {
        return false;
    }
    memset(record, 0, sizeof(*record));
    record->bytes = bytes;
    record->policy_bytes = le32(raw + 12U);
    record->capsule_bytes = le32(raw + 16U);
    record->status.phase = (companion_cota_trust_phase_t)raw[4];
    record->status.generation = le32(raw + 8U);
    if (record->policy_bytes == 0U || record->policy_bytes > COMPANION_COTA_TRUST_BYTES ||
        record->capsule_bytes > COMPANION_COTA_ROTATION_BYTES ||
        bytes != 24U + record->policy_bytes + record->capsule_bytes ||
        (record->status.phase == COMPANION_COTA_TRUST_IDLE) != (record->capsule_bytes == 0U) ||
        !companion_cota_trust_decode(raw + 20U, record->policy_bytes, &record->base) ||
        strcmp(record->base.environment, store->environment) != 0 ||
        mbedtls_sha256(raw + 20U, record->policy_bytes, record->status.policy_sha256, 0) != 0) {
        return false;
    }
    record->target = record->base;
    if (record->capsule_bytes != 0U) {
        const uint8_t *capsule = raw + 20U + record->policy_bytes;
        const companion_cota_trust_result_t rotation = companion_cota_trust_rotate(
            &record->base, capsule, record->capsule_bytes, &store->workspace, &record->target);
        if ((rotation != COMPANION_COTA_TRUST_OK &&
             rotation != COMPANION_COTA_TRUST_ALREADY_APPLIED) ||
            mbedtls_sha256(capsule, record->capsule_bytes, record->status.capsule_sha256, 0) != 0) {
            return false;
        }
    }
    size_t target_bytes;
    if (!companion_cota_trust_encode(&record->target, store->workspace.encoded_policy,
                                     sizeof(store->workspace.encoded_policy), &target_bytes) ||
        mbedtls_sha256(store->workspace.encoded_policy, target_bytes, record->status.target_sha256,
                       0) != 0) {
        return false;
    }
    record->status.policy_epoch = record->base.epoch;
    record->status.target_epoch = record->target.epoch;
    if (record->status.phase == COMPANION_COTA_TRUST_APPLIED) {
        record->status.policy_epoch = record->target.epoch;
        memcpy(record->status.policy_sha256, record->status.target_sha256, 32U);
    }
    return true;
}

static bool successor(const companion_cota_trust_record_t *before, const uint8_t *old,
                      const companion_cota_trust_record_t *after, const uint8_t *next) {
    if (before->status.generation == UINT32_MAX ||
        after->status.generation != before->status.generation + 1U) {
        return false;
    }
    if (before->status.phase == COMPANION_COTA_TRUST_IDLE &&
        after->status.phase == COMPANION_COTA_TRUST_PREPARED) {
        return before->policy_bytes == after->policy_bytes &&
               memcmp(old + 20U, next + 20U, before->policy_bytes) == 0;
    }
    if (before->status.phase == COMPANION_COTA_TRUST_PREPARED &&
        after->status.phase == COMPANION_COTA_TRUST_APPLIED) {
        return before->bytes == after->bytes && before->policy_bytes == after->policy_bytes &&
               memcmp(old + 20U, next + 20U, before->bytes - 24U) == 0;
    }
    return before->status.phase == COMPANION_COTA_TRUST_APPLIED &&
           after->status.phase == COMPANION_COTA_TRUST_IDLE &&
           before->status.target_epoch == after->status.policy_epoch &&
           memcmp(before->status.target_sha256, after->status.policy_sha256, 32U) == 0;
}

void companion_cota_trust_nvs_close(companion_cota_trust_nvs_t *store) {
    if (store != NULL) {
        if (store->has_handle) {
            nvs_close(store->handle);
        }
        memset(store, 0, sizeof(*store));
    }
}

bool companion_cota_trust_nvs_open(companion_cota_trust_nvs_t *store, const char *environment,
                                   companion_cota_trust_gate_fn gate, void *context) {
#if !defined(CONFIG_NVS_ENCRYPTION) || !CONFIG_NVS_ENCRYPTION
    (void)store;
    (void)environment;
    (void)gate;
    (void)context;
    return false;
#else
    if (store == NULL || store->has_handle || store->ready || environment == NULL || gate == NULL ||
        (strcmp(environment, "development") != 0 && strcmp(environment, "release") != 0)) {
        return false;
    }
    memset(store, 0, sizeof(*store));
    memcpy(store->environment, environment, strlen(environment) + 1U);
    store->gate = gate;
    store->context = context;
    if (nvs_open(namespace_name, NVS_READONLY, &store->handle) != ESP_OK) {
        companion_cota_trust_nvs_close(store);
        return false;
    }
    store->has_handle = true;
    for (unsigned i = 0; i < 2; ++i) {
        size_t bytes = sizeof(store->raw[i]);
        if (nvs_get_blob(store->handle, record_keys[i], store->raw[i], &bytes) != ESP_OK ||
            !decode_record(store, store->raw[i], bytes, &store->records[i])) {
            companion_cota_trust_nvs_close(store);
            return false;
        }
    }
    const uint32_t a = store->records[0].status.generation;
    const uint32_t b = store->records[1].status.generation;
    if (a == b) {
        if (store->records[0].bytes != store->records[1].bytes ||
            memcmp(store->raw[0], store->raw[1], store->records[0].bytes) != 0) {
            companion_cota_trust_nvs_close(store);
            return false;
        }
        store->active = 0U;
    } else {
        store->active = a > b ? 0U : 1U;
        const unsigned previous = 1U - store->active;
        if (!successor(&store->records[previous], store->raw[previous],
                       &store->records[store->active], store->raw[store->active])) {
            companion_cota_trust_nvs_close(store);
            return false;
        }
    }
    store->ready = true;
    return true;
#endif
}

bool companion_cota_trust_nvs_status(const companion_cota_trust_nvs_t *store,
                                     companion_cota_trust_status_t *out) {
    if (store == NULL || !store->ready || out == NULL) {
        return false;
    }
    *out = store->records[store->active].status;
    return true;
}

bool companion_cota_trust_nvs_readback(companion_cota_trust_nvs_t *store,
                                       companion_cota_trust_status_t *out) {
    if (store == NULL || !store->ready || !store->has_handle || out == NULL) {
        return false;
    }
    for (unsigned slot = 0; slot < 2U; ++slot) {
        size_t bytes = sizeof(store->pending);
        if (nvs_get_blob(store->handle, record_keys[slot], store->pending, &bytes) != ESP_OK ||
            bytes != store->records[slot].bytes ||
            memcmp(store->pending, store->raw[slot], bytes) != 0) {
            return false;
        }
    }
    return companion_cota_trust_nvs_status(store, out);
}

bool companion_cota_trust_nvs_capsule(const companion_cota_trust_nvs_t *store, uint8_t *out,
                                      size_t capacity, size_t *bytes) {
    if (store == NULL || !store->ready || out == NULL || bytes == NULL) {
        return false;
    }
    const companion_cota_trust_record_t *record = &store->records[store->active];
    unsigned slot = store->active;
    if (record->capsule_bytes == 0U && record->status.phase == COMPANION_COTA_TRUST_IDLE) {
        const unsigned previous = 1U - store->active;
        const companion_cota_trust_record_t *prior = &store->records[previous];
        if (prior->status.phase == COMPANION_COTA_TRUST_APPLIED &&
            prior->status.target_epoch == record->status.policy_epoch &&
            memcmp(prior->status.target_sha256, record->status.policy_sha256, 32U) == 0) {
            record = prior;
            slot = previous;
        }
    }
    if (record->capsule_bytes == 0U || record->capsule_bytes > capacity) {
        return false;
    }
    memcpy(out, store->raw[slot] + 20U + record->policy_bytes, record->capsule_bytes);
    *bytes = record->capsule_bytes;
    return true;
}

bool companion_cota_trust_nvs_policy(const companion_cota_trust_nvs_t *store,
                                     companion_cota_trust_t *out) {
    if (store == NULL || !store->ready || out == NULL) {
        return false;
    }
    const companion_cota_trust_record_t *record = &store->records[store->active];
    *out = record->status.phase == COMPANION_COTA_TRUST_APPLIED ? record->target : record->base;
    return true;
}

static bool publish(companion_cota_trust_nvs_t *store, size_t bytes) {
    const unsigned active = store->active;
    const unsigned next = 1U - active;
    const companion_cota_trust_status_t *before = &store->records[active].status;
    if (!decode_record(store, store->pending, bytes, &store->candidate) ||
        !successor(&store->records[active], store->raw[active], &store->candidate,
                   store->pending) ||
        !store->gate(store->context, before, &store->candidate.status)) {
        return false;
    }
    // An uncertain SDK write may already be durable. Reopen/reconcile before
    // any later admission; never keep using the old in-memory policy on error.
    store->ready = false;
    if (!store->writable) {
        nvs_handle_t handle;
        if ((store->last_sdk_error = nvs_open(namespace_name, NVS_READWRITE, &handle)) != ESP_OK) {
            return false;
        }
        nvs_close(store->handle);
        store->handle = handle;
        store->writable = true;
    }
    if (!store->gate(store->context, before, &store->candidate.status) ||
        (store->last_sdk_error =
             nvs_set_blob(store->handle, record_keys[next], store->pending, bytes)) != ESP_OK ||
        !store->gate(store->context, before, &store->candidate.status) ||
        (store->last_sdk_error = nvs_commit(store->handle)) != ESP_OK) {
        return false;
    }
    size_t actual = sizeof(store->raw[next]);
    if ((store->last_sdk_error =
             nvs_get_blob(store->handle, record_keys[next], store->raw[next], &actual)) != ESP_OK ||
        actual != bytes || memcmp(store->raw[next], store->pending, bytes) != 0) {
        return false;
    }
    actual = sizeof(store->pending);
    if ((store->last_sdk_error =
             nvs_get_blob(store->handle, record_keys[active], store->pending, &actual)) != ESP_OK ||
        actual != store->records[active].bytes ||
        memcmp(store->raw[active], store->pending, actual) != 0) {
        return false;
    }
    store->records[next] = store->candidate;
    store->active = (uint8_t)next;
    store->ready = true;
    return true;
}

static bool transition(companion_cota_trust_nvs_t *store, companion_cota_trust_phase_t phase,
                       const uint8_t *policy, size_t policy_bytes, const uint8_t *capsule,
                       size_t capsule_bytes) {
    const uint32_t generation = store->records[store->active].status.generation;
    if (generation == UINT32_MAX || policy_bytes == 0U ||
        policy_bytes > COMPANION_COTA_TRUST_BYTES ||
        capsule_bytes > COMPANION_COTA_ROTATION_BYTES) {
        return false;
    }
    memset(store->pending, 0, 20U);
    memcpy(store->pending, "CTP1", 4U);
    store->pending[4] = (uint8_t)phase;
    put32(store->pending + 8U, generation + 1U);
    put32(store->pending + 12U, (uint32_t)policy_bytes);
    put32(store->pending + 16U, (uint32_t)capsule_bytes);
    memcpy(store->pending + 20U, policy, policy_bytes);
    if (capsule_bytes != 0U) {
        memcpy(store->pending + 20U + policy_bytes, capsule, capsule_bytes);
    }
    const size_t bytes = 24U + policy_bytes + capsule_bytes;
    put32(store->pending + bytes - 4U, crc32(store->pending, bytes - 4U));
    return publish(store, bytes);
}

static bool retry_allowed(const companion_cota_trust_nvs_t *store) {
    const companion_cota_trust_status_t *status = &store->records[store->active].status;
    return store->gate(store->context, status, status);
}

bool companion_cota_trust_nvs_prepare(companion_cota_trust_nvs_t *store, const uint8_t *capsule,
                                      size_t bytes) {
    if (store == NULL || !store->ready || capsule == NULL || bytes == 0U ||
        bytes > COMPANION_COTA_ROTATION_BYTES) {
        return false;
    }
    store->last_sdk_error = ESP_OK;
    const companion_cota_trust_record_t *record = &store->records[store->active];
    const uint8_t *policy = store->raw[store->active] + 20U;
    if (record->status.phase != COMPANION_COTA_TRUST_IDLE) {
        return record->capsule_bytes == bytes &&
               memcmp(policy + record->policy_bytes, capsule, bytes) == 0 && retry_allowed(store);
    }
    const companion_cota_trust_result_t result = companion_cota_trust_rotate(
        &record->base, capsule, bytes, &store->workspace, &store->candidate.target);
    if (result == COMPANION_COTA_TRUST_ALREADY_APPLIED) {
        const companion_cota_trust_record_t *previous = &store->records[1U - store->active];
        if (previous->status.phase == COMPANION_COTA_TRUST_APPLIED &&
            previous->capsule_bytes == bytes &&
            memcmp(store->raw[1U - store->active] + 20U + previous->policy_bytes, capsule, bytes) ==
                0) {
            return retry_allowed(store);
        }
    }
    return (result == COMPANION_COTA_TRUST_OK || result == COMPANION_COTA_TRUST_ALREADY_APPLIED) &&
           transition(store, COMPANION_COTA_TRUST_PREPARED, policy, record->policy_bytes, capsule,
                      bytes);
}

bool companion_cota_trust_nvs_apply(companion_cota_trust_nvs_t *store,
                                    const uint8_t capsule_sha256[32]) {
    if (store == NULL || !store->ready || capsule_sha256 == NULL) {
        return false;
    }
    const companion_cota_trust_record_t *record = &store->records[store->active];
    if (record->status.phase == COMPANION_COTA_TRUST_IDLE ||
        memcmp(record->status.capsule_sha256, capsule_sha256, 32U) != 0) {
        return false;
    }
    if (record->status.phase == COMPANION_COTA_TRUST_APPLIED) {
        return retry_allowed(store);
    }
    const uint8_t *policy = store->raw[store->active] + 20U;
    return transition(store, COMPANION_COTA_TRUST_APPLIED, policy, record->policy_bytes,
                      policy + record->policy_bytes, record->capsule_bytes);
}

bool companion_cota_trust_nvs_finish(companion_cota_trust_nvs_t *store,
                                     const uint8_t capsule_sha256[32]) {
    if (store == NULL || !store->ready || capsule_sha256 == NULL) {
        return false;
    }
    const companion_cota_trust_record_t *record = &store->records[store->active];
    if (record->status.phase == COMPANION_COTA_TRUST_IDLE) {
        const companion_cota_trust_record_t *previous = &store->records[1U - store->active];
        return previous->status.phase == COMPANION_COTA_TRUST_APPLIED &&
               memcmp(previous->status.capsule_sha256, capsule_sha256, 32U) == 0 &&
               retry_allowed(store);
    }
    size_t policy_bytes;
    if (record->status.phase != COMPANION_COTA_TRUST_APPLIED ||
        memcmp(record->status.capsule_sha256, capsule_sha256, 32U) != 0 ||
        !companion_cota_trust_encode(&record->target, store->workspace.encoded_policy,
                                     sizeof(store->workspace.encoded_policy), &policy_bytes)) {
        return false;
    }
    return transition(store, COMPANION_COTA_TRUST_IDLE, store->workspace.encoded_policy,
                      policy_bytes, NULL, 0U);
}

bool companion_cota_trust_nvs_bind(const companion_cota_trust_nvs_t *store,
                                   companion_cota_policy_t *policy) {
    return store != NULL && store->ready &&
           store->records[store->active].status.phase == COMPANION_COTA_TRUST_IDLE &&
           companion_cota_trust_bind(&store->records[store->active].base, policy);
}
