#include "u5_cota_pair_record.h"
#include "u5_cota_pair_auth.h"

#include <string.h>

static void wipe(void *buffer, size_t length) {
    volatile uint8_t *bytes = buffer;
    while (length-- != 0U) {
        *bytes++ = 0U;
    }
}

static uint32_t read32(const uint8_t *bytes) {
    return (uint32_t)bytes[0] | (uint32_t)bytes[1] << 8U | (uint32_t)bytes[2] << 16U |
           (uint32_t)bytes[3] << 24U;
}

static uint32_t crc32(const uint8_t *bytes, size_t length) {
    uint32_t crc = UINT32_MAX;
    for (size_t i = 0U; i < length; ++i) {
        crc ^= bytes[i];
        for (unsigned bit = 0U; bit < 8U; ++bit) {
            crc = (crc >> 1U) ^ ((crc & 1U) != 0U ? UINT32_C(0xedb88320) : 0U);
        }
    }
    return ~crc;
}

static bool nonzero(const uint8_t *bytes, size_t length) {
    uint8_t value = 0U;
    for (size_t i = 0U; i < length; ++i) {
        value |= bytes[i];
    }
    return value != 0U;
}

static bool equal(const uint8_t *a, const uint8_t *b, size_t length) {
    uint8_t difference = 0U;
    for (size_t i = 0U; i < length; ++i) {
        difference |= a[i] ^ b[i];
    }
    return difference == 0U;
}

bool u5_cota_pair_record_load(u5_cota_pair_storage_read_fn read, void *context,
                              const uint8_t local_uid[12], u5_cota_pair_record_t *record) {
    uint8_t copies[2][U5_COTA_PAIR_RECORD_BYTES] = {{0}};
    uint8_t key_id[8] = {0};
    u5_cota_pair_record_t decoded = {0};
    bool valid = false;
    if (record == NULL) {
        return false;
    }
    wipe(record, sizeof(*record));
    if (read == NULL || local_uid == NULL || !nonzero(local_uid, 12U) ||
        !read(context, 0U, copies[0], sizeof(copies[0])) ||
        !read(context, 1U, copies[1], sizeof(copies[1])) ||
        !equal(copies[0], copies[1], sizeof(copies[0])) || memcmp(copies[0], "CPR1", 4U) != 0 ||
        read32(copies[0] + 66U) != crc32(copies[0], 66U)) {
        goto cleanup;
    }
    decoded.generation = read32(copies[0] + 4U);
    memcpy(decoded.pair_key, copies[0] + 8U, sizeof(decoded.pair_key));
    memcpy(decoded.s3_mac, copies[0] + 48U, sizeof(decoded.s3_mac));
    memcpy(decoded.u5_uid, copies[0] + 54U, sizeof(decoded.u5_uid));
    if (decoded.generation == 0U || !nonzero(decoded.pair_key, sizeof(decoded.pair_key)) ||
        !nonzero(decoded.s3_mac, sizeof(decoded.s3_mac)) || (decoded.s3_mac[0] & 1U) != 0U ||
        !equal(local_uid, decoded.u5_uid, sizeof(decoded.u5_uid)) ||
        !u5_cota_auth_pair_key_id(decoded.pair_key, key_id) || !nonzero(key_id, sizeof(key_id)) ||
        !equal(key_id, copies[0] + 40U, sizeof(key_id))) {
        goto cleanup;
    }
    *record = decoded;
    valid = true;
cleanup:
    wipe(copies, sizeof(copies));
    wipe(key_id, sizeof(key_id));
    wipe(&decoded, sizeof(decoded));
    return valid;
}

static void put32(uint8_t *bytes, uint32_t value) {
    for (unsigned i = 0U; i < 4U; ++i) {
        bytes[i] = (uint8_t)(value >> (8U * i));
    }
}

static bool encode(const uint8_t local_uid[12], const u5_cota_pair_record_t *record,
                   uint8_t expected[U5_COTA_PAIR_STORAGE_BYTES]) {
    uint8_t key_id[8] = {0};
    if (local_uid == NULL || record == NULL || record->generation == 0U ||
        !nonzero(local_uid, 12U) || !equal(local_uid, record->u5_uid, 12U) ||
        !nonzero(record->pair_key, 32U) || !nonzero(record->s3_mac, 6U) ||
        (record->s3_mac[0] & 1U) != 0U || !u5_cota_auth_pair_key_id(record->pair_key, key_id) ||
        !nonzero(key_id, sizeof(key_id))) {
        wipe(key_id, sizeof(key_id));
        return false;
    }
    memset(expected, 0xff, U5_COTA_PAIR_STORAGE_BYTES);
    memcpy(expected, "CPR1", 4U);
    put32(expected + 4U, record->generation);
    memcpy(expected + 8U, record->pair_key, 32U);
    memcpy(expected + 40U, key_id, sizeof(key_id));
    memcpy(expected + 48U, record->s3_mac, 6U);
    memcpy(expected + 54U, record->u5_uid, 12U);
    put32(expected + 66U, crc32(expected, 66U));
    wipe(key_id, sizeof(key_id));
    return true;
}

static bool erased(const uint8_t *bytes, size_t length) {
    uint8_t difference = 0U;
    for (size_t i = 0U; i < length; ++i) {
        difference |= bytes[i] ^ UINT8_MAX;
    }
    return difference == 0U;
}

static bool inspect(const u5_cota_pair_install_config_t *config,
                    const uint8_t expected[U5_COTA_PAIR_STORAGE_BYTES],
                    uint8_t copies[2][U5_COTA_PAIR_STORAGE_BYTES]) {
    for (uint8_t slot = 0U; slot < 2U; ++slot) {
        if (!config->read(config->context, slot, copies[slot], U5_COTA_PAIR_STORAGE_BYTES)) {
            return false;
        }
        for (size_t offset = 0U; offset < U5_COTA_PAIR_STORAGE_BYTES;
             offset += U5_COTA_PAIR_PROGRAM_BYTES) {
            if (!equal(copies[slot] + offset, expected + offset, U5_COTA_PAIR_PROGRAM_BYTES) &&
                !erased(copies[slot] + offset, U5_COTA_PAIR_PROGRAM_BYTES)) {
                return false;
            }
        }
    }
    return true;
}

u5_cota_pair_install_result_t
u5_cota_pair_record_install(const u5_cota_pair_install_config_t *config,
                            const uint8_t local_uid[12], const u5_cota_pair_record_t *record) {
    _Alignas(U5_COTA_PAIR_PROGRAM_BYTES) uint8_t expected[U5_COTA_PAIR_STORAGE_BYTES] = {0};
    uint8_t copies[2][U5_COTA_PAIR_STORAGE_BYTES] = {{0}};
    bool attempted = false;
    u5_cota_pair_install_result_t result = U5_COTA_PAIR_INSTALL_REFUSED;
    if (config == NULL || config->read == NULL || config->program == NULL ||
        config->guard == NULL || !encode(local_uid, record, expected) ||
        !config->guard(config->context, record) || !inspect(config, expected, copies)) {
        goto cleanup;
    }
    for (uint8_t slot = 0U; slot < 2U; ++slot) {
        for (size_t offset = 0U; offset < U5_COTA_PAIR_STORAGE_BYTES;
             offset += U5_COTA_PAIR_PROGRAM_BYTES) {
            if (!config->guard(config->context, record) || !inspect(config, expected, copies)) {
                goto cleanup;
            }
            if (equal(copies[slot] + offset, expected + offset, U5_COTA_PAIR_PROGRAM_BYTES)) {
                continue;
            }
            attempted = true;
            if (!config->program(config->context, slot, offset, expected + offset,
                                 U5_COTA_PAIR_PROGRAM_BYTES) ||
                !config->guard(config->context, record) || !inspect(config, expected, copies) ||
                !equal(copies[slot] + offset, expected + offset, U5_COTA_PAIR_PROGRAM_BYTES)) {
                goto cleanup;
            }
        }
    }
    if (config->guard(config->context, record) && inspect(config, expected, copies) &&
        equal(copies[0], expected, sizeof(expected)) &&
        equal(copies[1], expected, sizeof(expected)) && config->guard(config->context, record)) {
        result = attempted ? U5_COTA_PAIR_INSTALL_INSTALLED : U5_COTA_PAIR_INSTALL_PRESENT;
    }
cleanup:
    wipe(expected, sizeof(expected));
    wipe(copies, sizeof(copies));
    return result == U5_COTA_PAIR_INSTALL_REFUSED && attempted ? U5_COTA_PAIR_INSTALL_UNCERTAIN
                                                               : result;
}
