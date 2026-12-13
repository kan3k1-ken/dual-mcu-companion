#ifndef COMPANION_U5_COTA_HEALTH_H
#define COMPANION_U5_COTA_HEALTH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_U5_COTA_HEALTH_BYTES 92U
#ifndef COMPANION_COTA_USB_BOARD_ONLY
#define COMPANION_COTA_USB_BOARD_ONLY 0
#endif
#if COMPANION_COTA_USB_BOARD_ONLY == 1
#define COMPANION_U5_COTA_HEALTH_FACT_MASK UINT32_C(0xe7)
#define COMPANION_U5_COTA_HEALTH_SCHEMA 2U
#elif COMPANION_COTA_USB_BOARD_ONLY == 0
#define COMPANION_U5_COTA_HEALTH_FACT_MASK UINT32_C(0xff)
#define COMPANION_U5_COTA_HEALTH_SCHEMA 1U
#else
#error "USB board qualification must be explicitly 0 or 1"
#endif
#define COMPANION_U5_COTA_HEALTH_MAX_OBSERVATION_AGE_MS 1000U

enum {
    COMPANION_U5_COTA_HEALTH_SCHEDULER = 1U << 0,
    COMPANION_U5_COTA_HEALTH_WATCHDOG = 1U << 1,
    COMPANION_U5_COTA_HEALTH_LINK = 1U << 2,
    COMPANION_U5_COTA_HEALTH_POWER = 1U << 3,
    COMPANION_U5_COTA_HEALTH_MOTION = 1U << 4,
    COMPANION_U5_COTA_HEALTH_UI = 1U << 5,
    COMPANION_U5_COTA_HEALTH_PERSISTENCE = 1U << 6,
    COMPANION_U5_COTA_HEALTH_PERIPHERALS = 1U << 7
};

typedef struct {
    uint32_t valid_mask, healthy_mask, observed_at_ms;
    uint32_t security_counter, rollback_floor;
    uint8_t package_sha256[32], image_sha256[32];
} companion_u5_cota_health_t;

bool companion_u5_cota_health_validate(const companion_u5_cota_health_t *health);
bool companion_u5_cota_health_encode(const companion_u5_cota_health_t *health, uint8_t *wire,
                                     size_t capacity);
bool companion_u5_cota_health_decode(const uint8_t *wire, size_t length,
                                     companion_u5_cota_health_t *health);

#endif
