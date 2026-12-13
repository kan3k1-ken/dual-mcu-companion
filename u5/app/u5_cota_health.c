#include "u5_cota_health.h"

#include <string.h>

static bool nonzero(const uint8_t *bytes, size_t length) {
    uint8_t value = 0U;
    for (size_t index = 0U; index < length; ++index) {
        value |= bytes[index];
    }
    return value != 0U;
}

static uint32_t read32(const uint8_t *bytes) {
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8U) | ((uint32_t)bytes[2] << 16U) |
           ((uint32_t)bytes[3] << 24U);
}

static void write32(uint8_t *bytes, uint32_t value) {
    for (size_t index = 0U; index < 4U; ++index) {
        bytes[index] = (uint8_t)(value >> (8U * index));
    }
}

bool companion_u5_cota_health_validate(const companion_u5_cota_health_t *health) {
    return health != NULL && health->valid_mask == COMPANION_U5_COTA_HEALTH_FACT_MASK &&
           (health->healthy_mask & ~health->valid_mask) == 0U && health->observed_at_ms != 0U &&
           health->security_counter >= health->rollback_floor &&
           nonzero(health->package_sha256, sizeof(health->package_sha256)) &&
           nonzero(health->image_sha256, sizeof(health->image_sha256));
}

bool companion_u5_cota_health_encode(const companion_u5_cota_health_t *health, uint8_t *wire,
                                     size_t capacity) {
    if (!companion_u5_cota_health_validate(health) || wire == NULL ||
        capacity < COMPANION_U5_COTA_HEALTH_BYTES) {
        return false;
    }
    memset(wire, 0, COMPANION_U5_COTA_HEALTH_BYTES);
    memcpy(wire, "CHU1", 4U);
    wire[4U] = COMPANION_U5_COTA_HEALTH_SCHEMA;
    write32(wire + 8U, health->valid_mask);
    write32(wire + 12U, health->healthy_mask);
    write32(wire + 16U, health->observed_at_ms);
    write32(wire + 20U, health->security_counter);
    write32(wire + 24U, health->rollback_floor);
    memcpy(wire + 28U, health->package_sha256, sizeof(health->package_sha256));
    memcpy(wire + 60U, health->image_sha256, sizeof(health->image_sha256));
    return true;
}

bool companion_u5_cota_health_decode(const uint8_t *wire, size_t length,
                                     companion_u5_cota_health_t *health) {
    companion_u5_cota_health_t decoded;
    if (wire == NULL || health == NULL || length != COMPANION_U5_COTA_HEALTH_BYTES ||
        memcmp(wire, "CHU1", 4U) != 0 || wire[4U] != COMPANION_U5_COTA_HEALTH_SCHEMA ||
        wire[5U] != 0U || wire[6U] != 0U || wire[7U] != 0U) {
        return false;
    }
    memset(&decoded, 0, sizeof(decoded));
    decoded.valid_mask = read32(wire + 8U);
    decoded.healthy_mask = read32(wire + 12U);
    decoded.observed_at_ms = read32(wire + 16U);
    decoded.security_counter = read32(wire + 20U);
    decoded.rollback_floor = read32(wire + 24U);
    memcpy(decoded.package_sha256, wire + 28U, sizeof(decoded.package_sha256));
    memcpy(decoded.image_sha256, wire + 60U, sizeof(decoded.image_sha256));
    if (!companion_u5_cota_health_validate(&decoded)) {
        return false;
    }
    *health = decoded;
    return true;
}
