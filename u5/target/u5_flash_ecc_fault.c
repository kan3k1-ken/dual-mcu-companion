#include "u5_flash_ecc_fault.h"

volatile companion_u5_flash_ecc_fault_snapshot_t g_u5_flash_eccd_snapshot;

bool companion_u5_flash_ecc_fault_capture(uint32_t eccr, uint32_t exception_number, uint32_t pc,
                                          uint32_t lr, uint32_t xpsr) {
    if ((eccr & COMPANION_U5_FLASH_ECCR_DETECTED_BIT) == 0U) {
        return false;
    }

    g_u5_flash_eccd_snapshot.valid = 0U;
    g_u5_flash_eccd_snapshot.eccr = eccr;
    g_u5_flash_eccd_snapshot.address_field = eccr & COMPANION_U5_FLASH_ECCR_ADDR_MASK;
    g_u5_flash_eccd_snapshot.bank = (eccr & COMPANION_U5_FLASH_ECCR_BANK_BIT) == 0U ? 1U : 2U;
    g_u5_flash_eccd_snapshot.exception_number = exception_number;
    g_u5_flash_eccd_snapshot.pc = pc;
    g_u5_flash_eccd_snapshot.lr = lr;
    g_u5_flash_eccd_snapshot.xpsr = xpsr;
    g_u5_flash_eccd_snapshot.valid = 1U;
    return true;
}
