#include "u5_flash_ecc_fault.h"

#include <stdio.h>

static int require(bool condition, const char *message) {
    if (!condition) {
        (void)fprintf(stderr, "FAIL: %s\n", message);
        return 1;
    }
    return 0;
}

int main(void) {
    const uint32_t detected_eccr =
        COMPANION_U5_FLASH_ECCR_DETECTED_BIT | COMPANION_U5_FLASH_ECCR_BANK_BIT | 0x00054321U;

    if (require(!companion_u5_flash_ecc_fault_capture(0x00000123U, 2U, 3U, 4U, 5U),
                "ordinary NMI must not publish an ECCD snapshot") ||
        require(companion_u5_flash_ecc_fault_capture(detected_eccr, 2U, 0x08024567U, 0x08023457U,
                                                     0x21000000U),
                "ECCD event must be captured") ||
        require(g_u5_flash_eccd_snapshot.valid == 1U, "snapshot must publish last") ||
        require(g_u5_flash_eccd_snapshot.eccr == detected_eccr, "raw ECCR is retained") ||
        require(g_u5_flash_eccd_snapshot.address_field == 0x00054321U,
                "ECCR address field is retained") ||
        require(g_u5_flash_eccd_snapshot.bank == 2U, "bank-two marker is decoded") ||
        require(g_u5_flash_eccd_snapshot.exception_number == 2U, "NMI exception is retained") ||
        require(g_u5_flash_eccd_snapshot.pc == 0x08024567U, "stacked PC is retained") ||
        require(g_u5_flash_eccd_snapshot.lr == 0x08023457U, "stacked LR is retained") ||
        require(g_u5_flash_eccd_snapshot.xpsr == 0x21000000U, "stacked xPSR is retained") ||
        require(companion_u5_flash_ecc_fault_capture(
                    COMPANION_U5_FLASH_ECCR_DETECTED_BIT | 0x00000020U, 2U, 9U, 8U, 7U),
                "bank-one ECCD event must be captured") ||
        require(g_u5_flash_eccd_snapshot.bank == 1U, "bank-one default is decoded") ||
        require(g_u5_flash_eccd_snapshot.address_field == 0x20U,
                "new capture replaces old address")) {
        return 1;
    }

    (void)puts("U5 Flash ECCD snapshot: 2 groups PASS");
    return 0;
}
