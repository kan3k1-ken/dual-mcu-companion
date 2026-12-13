#ifndef COMPANION_U5_FLASH_ECC_FAULT_H
#define COMPANION_U5_FLASH_ECC_FAULT_H

#include <stdbool.h>
#include <stdint.h>

enum {
    COMPANION_U5_FLASH_ECCR_ADDR_MASK = 0x000FFFFFU,
    COMPANION_U5_FLASH_ECCR_BANK_BIT = 1U << 21,
};

#define COMPANION_U5_FLASH_ECCR_DETECTED_BIT UINT32_C(0x80000000)

typedef struct {
    uint32_t valid;
    uint32_t eccr;
    uint32_t address_field;
    uint32_t bank;
    uint32_t exception_number;
    uint32_t pc;
    uint32_t lr;
    uint32_t xpsr;
} companion_u5_flash_ecc_fault_snapshot_t;

extern volatile companion_u5_flash_ecc_fault_snapshot_t g_u5_flash_eccd_snapshot;

/* Returns true only for a Flash double-ECC event and publishes a debugger snapshot. */
bool companion_u5_flash_ecc_fault_capture(uint32_t eccr, uint32_t exception_number, uint32_t pc,
                                          uint32_t lr, uint32_t xpsr);

#endif
