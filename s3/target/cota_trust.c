#include "cota_trust.h"
#include "cbor.h"
#include "mbedtls/sha256.h"
#include <string.h>

static bool parse(const uint8_t *data, size_t bytes, CborParser *p, CborValue *v) {
    if (cbor_parser_init(data, bytes, 0, p, v) != CborNoError ||
        cbor_value_validate(v, CborValidateCanonicalFormat | CborValidateMapKeysAreUnique) !=
            CborNoError) {
        return false;
    }
    CborValue end = *v;
    if (cbor_value_is_tag(&end) && cbor_value_advance_fixed(&end) != CborNoError) {
        return false;
    }
    return cbor_value_advance(&end) == CborNoError &&
           cbor_value_get_next_byte(&end) == data + bytes;
}
static bool number(CborValue *v, uint32_t *out) {
    uint64_t n;
    if (!cbor_value_is_unsigned_integer(v) || cbor_value_get_uint64(v, &n) != CborNoError ||
        n > UINT32_MAX) {
        return false;
    }
    *out = (uint32_t)n;
    return cbor_value_advance_fixed(v) == CborNoError;
}
static bool equal_number(CborValue *v, uint32_t expected) {
    uint32_t n;
    return number(v, &n) && n == expected;
}
static bool container(CborValue *v, CborValue *child, bool map, size_t count) {
    size_t n;
    if (map ? !cbor_value_is_map(v) : !cbor_value_is_array(v)) {
        return false;
    }
    return (map ? cbor_value_get_map_length(v, &n) : cbor_value_get_array_length(v, &n)) ==
               CborNoError &&
           n == count && cbor_value_enter_container(v, child) == CborNoError;
}
static bool leave(CborValue *v, CborValue *child) {
    return cbor_value_at_end(child) && cbor_value_leave_container(v, child) == CborNoError;
}
static bool blob(CborValue *v, uint8_t *out, size_t capacity, size_t *length) {
    size_t n;
    if (!cbor_value_is_byte_string(v) || cbor_value_get_string_length(v, &n) != CborNoError ||
        n > capacity) {
        return false;
    }
    *length = n;
    return cbor_value_copy_byte_string(v, out, &n, v) == CborNoError;
}
static bool exact_blob(CborValue *v, uint8_t *out, size_t bytes) {
    size_t n;
    return blob(v, out, bytes, &n) && n == bytes;
}
static bool text(CborValue *v, char out[12]) {
    size_t n = 11U;
    if (!cbor_value_is_text_string(v) ||
        cbor_value_copy_text_string(v, out, &n, v) != CborNoError || n == 0U || n > 11U ||
        memchr(out, 0, n) != NULL) {
        return false;
    }
    out[n] = 0;
    return true;
}
static bool environment_valid(const char env[12]) {
    return memchr(env, 0, 12U) != NULL &&
           (strcmp(env, "development") == 0 || strcmp(env, "release") == 0);
}
static bool key_valid(const companion_cota_key_t *key) {
    uint8_t hash[32];
    return key->enabled && key->id_bytes == 32U &&
           companion_cota_public_key_valid(key->public_key, sizeof(key->public_key)) &&
           mbedtls_sha256(key->public_key, sizeof(key->public_key), hash, 0) == 0 &&
           memcmp(hash, key->id, sizeof(hash)) == 0;
}
static bool key_equal(const companion_cota_key_t *a, const companion_cota_key_t *b) {
    return a->enabled && b->enabled && memcmp(a->id, b->id, 32U) == 0 &&
           memcmp(a->public_key, b->public_key, 65U) == 0;
}
static bool state_valid(const companion_cota_trust_t *state) {
    if (state == NULL || !environment_valid(state->environment) ||
        (!state->keys[0].enabled && !state->keys[1].enabled)) {
        return false;
    }
    for (unsigned i = 0; i < 2; ++i) {
        if (state->keys[i].enabled && !key_valid(&state->keys[i])) {
            return false;
        }
    }
    return !(state->keys[0].enabled && state->keys[1].enabled &&
             memcmp(state->keys[0].id, state->keys[1].id, 32U) == 0);
}

bool companion_cota_trust_decode(const uint8_t *data, size_t bytes, companion_cota_trust_t *out) {
    if (data == NULL || out == NULL || bytes == 0U || bytes > COMPANION_COTA_TRUST_BYTES) {
        return false;
    }
    CborParser parser;
    CborValue root, map, array;
    companion_cota_trust_t state = {0};
    if (!parse(data, bytes, &parser, &root) || !container(&root, &map, true, 4U) ||
        !equal_number(&map, 1U) || !equal_number(&map, 1U) || !equal_number(&map, 2U) ||
        !text(&map, state.environment) || !equal_number(&map, 3U) || !number(&map, &state.epoch) ||
        !equal_number(&map, 4U) || !container(&map, &array, false, 2U)) {
        return false;
    }
    for (unsigned i = 0; i < 2; ++i) {
        if (cbor_value_is_null(&array)) {
            if (cbor_value_advance_fixed(&array) != CborNoError) {
                return false;
            }
        } else {
            CborValue slot;
            companion_cota_key_t *key = &state.keys[i];
            if (!container(&array, &slot, true, 2U) || !equal_number(&slot, 1U) ||
                !exact_blob(&slot, key->id, 32U) || !equal_number(&slot, 2U) ||
                !exact_blob(&slot, key->public_key, 65U) || !leave(&array, &slot)) {
                return false;
            }
            key->enabled = true;
            key->id_bytes = 32U;
        }
    }
    if (!leave(&map, &array) || !leave(&root, &map) || !state_valid(&state)) {
        return false;
    }
    *out = state;
    return true;
}

bool companion_cota_trust_encode(const companion_cota_trust_t *state, uint8_t *out, size_t capacity,
                                 size_t *bytes) {
    if (out == NULL || bytes == NULL || !state_valid(state)) {
        return false;
    }
    CborEncoder encoder, map, array;
    cbor_encoder_init(&encoder, out, capacity, 0);
    if (cbor_encoder_create_map(&encoder, &map, 4U) != CborNoError ||
        cbor_encode_uint(&map, 1U) != CborNoError || cbor_encode_uint(&map, 1U) != CborNoError ||
        cbor_encode_uint(&map, 2U) != CborNoError ||
        cbor_encode_text_stringz(&map, state->environment) != CborNoError ||
        cbor_encode_uint(&map, 3U) != CborNoError ||
        cbor_encode_uint(&map, state->epoch) != CborNoError ||
        cbor_encode_uint(&map, 4U) != CborNoError ||
        cbor_encoder_create_array(&map, &array, 2U) != CborNoError) {
        return false;
    }
    for (unsigned i = 0; i < 2; ++i) {
        const companion_cota_key_t *key = &state->keys[i];
        if (!key->enabled) {
            if (cbor_encode_null(&array) != CborNoError) {
                return false;
            }
        } else {
            CborEncoder slot;
            if (cbor_encoder_create_map(&array, &slot, 2U) != CborNoError ||
                cbor_encode_uint(&slot, 1U) != CborNoError ||
                cbor_encode_byte_string(&slot, key->id, 32U) != CborNoError ||
                cbor_encode_uint(&slot, 2U) != CborNoError ||
                cbor_encode_byte_string(&slot, key->public_key, 65U) != CborNoError ||
                cbor_encoder_close_container_checked(&array, &slot) != CborNoError) {
                return false;
            }
        }
    }
    if (cbor_encoder_close_container_checked(&map, &array) != CborNoError ||
        cbor_encoder_close_container_checked(&encoder, &map) != CborNoError) {
        return false;
    }
    *bytes = cbor_encoder_get_buffer_size(&encoder, out);
    return *bytes <= COMPANION_COTA_TRUST_BYTES;
}

typedef struct {
    bool add, reaffirm;
    char environment[12];
    uint32_t epoch, slot;
    uint8_t predecessor[32];
    companion_cota_key_t target;
} rotation_t;

static bool rotation_decode(const uint8_t *data, size_t bytes, rotation_t *rotation) {
    CborParser parser;
    CborValue root, map;
    char action[12];
    memset(rotation, 0, sizeof(*rotation));
    if (!parse(data, bytes, &parser, &root) || !container(&root, &map, true, 8U) ||
        !equal_number(&map, 1U) || !equal_number(&map, 1U) || !equal_number(&map, 2U) ||
        !text(&map, action) ||
        (strcmp(action, "add") != 0 && strcmp(action, "retire") != 0 &&
         strcmp(action, "reaffirm") != 0) ||
        !equal_number(&map, 3U) || !text(&map, rotation->environment) ||
        !environment_valid(rotation->environment) || !equal_number(&map, 4U) ||
        !number(&map, &rotation->epoch) || rotation->epoch == 0U || !equal_number(&map, 5U) ||
        !exact_blob(&map, rotation->predecessor, 32U) || !equal_number(&map, 6U) ||
        !number(&map, &rotation->slot) || rotation->slot > 1U || !equal_number(&map, 7U) ||
        !exact_blob(&map, rotation->target.id, 32U) || !equal_number(&map, 8U) ||
        !exact_blob(&map, rotation->target.public_key, 65U) || !leave(&root, &map)) {
        return false;
    }
    rotation->add = strcmp(action, "add") == 0;
    rotation->reaffirm = strcmp(action, "reaffirm") == 0;
    rotation->target.enabled = true;
    rotation->target.id_bytes = 32U;
    return key_valid(&rotation->target);
}

companion_cota_trust_result_t companion_cota_trust_rotate(const companion_cota_trust_t *current,
                                                          const uint8_t *capsule, size_t bytes,
                                                          companion_cota_trust_workspace_t *w,
                                                          companion_cota_trust_t *out) {
    if (capsule == NULL || w == NULL || out == NULL || bytes == 0U ||
        bytes > COMPANION_COTA_ROTATION_BYTES || !state_valid(current)) {
        return COMPANION_COTA_TRUST_INVALID;
    }
    CborParser parser;
    CborValue root, array, map;
    CborTag tag;
    uint8_t protected[64], signature[64], kid[32];
    size_t protected_bytes, payload_bytes;
    if (!parse(capsule, bytes, &parser, &root) || !cbor_value_is_tag(&root) ||
        cbor_value_get_tag(&root, &tag) != CborNoError || tag != 18U ||
        cbor_value_advance_fixed(&root) != CborNoError || !container(&root, &array, false, 4U) ||
        !blob(&array, protected, sizeof(protected), &protected_bytes) ||
        !container(&array, &map, true, 0U) || !leave(&array, &map) ||
        !blob(&array, w->payload, sizeof(w->payload), &payload_bytes) ||
        !exact_blob(&array, signature, 64U) || !leave(&root, &array) ||
        !parse(protected, protected_bytes, &parser, &root) || !container(&root, &map, true, 2U) ||
        !equal_number(&map, 1U) || !cbor_value_is_negative_integer(&map)) {
        return COMPANION_COTA_TRUST_INVALID;
    }
    int64_t algorithm;
    if (cbor_value_get_int64_checked(&map, &algorithm) != CborNoError || algorithm != -7 ||
        cbor_value_advance_fixed(&map) != CborNoError || !equal_number(&map, 4U) ||
        !exact_blob(&map, kid, 32U) || !leave(&root, &map)) {
        return COMPANION_COTA_TRUST_INVALID;
    }
    unsigned signer = 2U;
    for (unsigned i = 0; i < 2; ++i) {
        if (current->keys[i].enabled && memcmp(current->keys[i].id, kid, 32U) == 0) {
            signer = i;
        }
    }
    if (signer == 2U) {
        return COMPANION_COTA_TRUST_SIGNER_REJECTED;
    }
    CborEncoder encoder, signature_array;
    const uint8_t aad[] = "COMPANION-COTA-KEY-V1";
    cbor_encoder_init(&encoder, w->signature_input, sizeof(w->signature_input), 0);
    if (cbor_encoder_create_array(&encoder, &signature_array, 4U) != CborNoError ||
        cbor_encode_text_stringz(&signature_array, "Signature1") != CborNoError ||
        cbor_encode_byte_string(&signature_array, protected, protected_bytes) != CborNoError ||
        cbor_encode_byte_string(&signature_array, aad, sizeof(aad) - 1U) != CborNoError ||
        cbor_encode_byte_string(&signature_array, w->payload, payload_bytes) != CborNoError ||
        cbor_encoder_close_container_checked(&encoder, &signature_array) != CborNoError) {
        return COMPANION_COTA_TRUST_INVALID;
    }
    uint8_t digest[32];
    if (mbedtls_sha256(w->signature_input,
                       cbor_encoder_get_buffer_size(&encoder, w->signature_input), digest,
                       0) != 0 ||
        !companion_cota_verify_es256(current->keys[signer].public_key, 65U, digest, 32U, signature,
                                     64U)) {
        return COMPANION_COTA_TRUST_SIGNATURE_REJECTED;
    }
    rotation_t rotation;
    if (!rotation_decode(w->payload, payload_bytes, &rotation)) {
        return COMPANION_COTA_TRUST_INVALID;
    }
    if (strcmp(current->environment, rotation.environment) != 0 ||
        (!rotation.reaffirm && rotation.slot == signer)) {
        return COMPANION_COTA_TRUST_TRANSITION_REJECTED;
    }
    w->candidate = *current;
    companion_cota_key_t *target = &w->candidate.keys[rotation.slot];
    const bool retry = rotation.epoch == current->epoch;
    if (rotation.reaffirm && !key_equal(target, &rotation.target)) {
        return COMPANION_COTA_TRUST_TRANSITION_REJECTED;
    }
    // Reconstruct only the signed immediate predecessor before checking its hash.
    if (retry) {
        if (rotation.reaffirm) {
            if (!key_equal(target, &rotation.target)) {
                return COMPANION_COTA_TRUST_TRANSITION_REJECTED;
            }
        } else if (rotation.add ? !key_equal(target, &rotation.target) : target->enabled) {
            return COMPANION_COTA_TRUST_TRANSITION_REJECTED;
        } else if (rotation.add) {
            memset(target, 0, sizeof(*target));
        } else {
            *target = rotation.target;
        }
        --w->candidate.epoch;
    }
    size_t encoded_bytes;
    if (w->candidate.epoch == UINT32_MAX || rotation.epoch != w->candidate.epoch + 1U ||
        !companion_cota_trust_encode(&w->candidate, w->encoded_policy, sizeof(w->encoded_policy),
                                     &encoded_bytes) ||
        mbedtls_sha256(w->encoded_policy, encoded_bytes, digest, 0) != 0 ||
        memcmp(digest, rotation.predecessor, 32U) != 0 ||
        (rotation.reaffirm
             ? !key_equal(target, &rotation.target)
             : (rotation.add ? target->enabled : !key_equal(target, &rotation.target)))) {
        return COMPANION_COTA_TRUST_TRANSITION_REJECTED;
    }
    if (rotation.reaffirm) {
        *target = rotation.target;
    } else if (rotation.add) {
        *target = rotation.target;
    } else {
        memset(target, 0, sizeof(*target));
    }
    w->candidate.epoch = rotation.epoch;
    if (!state_valid(&w->candidate)) {
        return COMPANION_COTA_TRUST_TRANSITION_REJECTED;
    }
    *out = w->candidate;
    return retry ? COMPANION_COTA_TRUST_ALREADY_APPLIED : COMPANION_COTA_TRUST_OK;
}

bool companion_cota_trust_bind(const companion_cota_trust_t *state,
                               companion_cota_policy_t *policy) {
    if (policy == NULL || !state_valid(state) || !environment_valid(policy->environment) ||
        strcmp(policy->environment, state->environment) != 0) {
        return false;
    }
    memcpy(policy->keys, state->keys, sizeof(policy->keys));
    return true;
}
