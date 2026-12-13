/* Exact target functions are extracted by the public focused runner. The
 * process-local Flash mapping and HAL calls below are desktop fixtures only. */
#include "u5_ota_partitions.h"
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>

typedef struct {
    uint32_t TypeErase, Banks, Page, NbPages;
} FLASH_EraseInitTypeDef;
typedef int HAL_StatusTypeDef;
enum {
    HAL_OK = 0,
    FLASH_TYPEERASE_PAGES = 1,
    FLASH_BANK_1 = 1,
    FLASH_BANK_2 = 2,
    FLASH_TYPEPROGRAM_QUADWORD = 3
};
static bool allowed_power, allowed_safety, lose_at_unlock, fail_invalidate, pending_write;
static uint32_t pending_write_address;
static unsigned programs, erases, unlocks, locks, invalidations, lose_after, loss_mode,
    effects_after_loss;
static bool flash_cache_invalidate_fixture(void) {
    ++invalidations;
    if (fail_invalidate) {
        pending_write = false;
        return false;
    }
    if (pending_write) {
        memset((void *)(uintptr_t)pending_write_address, 0x5a, 16U);
        pending_write = false;
    }
    return true;
}
#define COMPANION_U5_FLASH_CACHE_INVALIDATE_HOOK flash_cache_invalidate_fixture
#include "u5_flash_cache.h"
static void lose(void) {
    if (loss_mode == 0U)
        allowed_power = false;
    else
        allowed_safety = false;
}
static bool stable_power(void *context) {
    (void)context;
    return allowed_power;
}
static bool safety_ok(void *context) {
    (void)context;
    return allowed_safety;
}
static HAL_StatusTypeDef HAL_FLASH_Unlock(void) {
    ++unlocks;
    if (lose_at_unlock)
        lose();
    return HAL_OK;
}
static HAL_StatusTypeDef HAL_FLASH_Lock(void) {
    ++locks;
    return HAL_OK;
}
static HAL_StatusTypeDef HAL_FLASHEx_Erase(FLASH_EraseInitTypeDef *erase, uint32_t *error) {
    if (!allowed_power || !allowed_safety)
        ++effects_after_loss;
    ++erases;
    *error = UINT32_MAX;
    (void)erase;
    if (erases == lose_after)
        lose();
    return HAL_OK;
}
static HAL_StatusTypeDef HAL_FLASH_Program(uint32_t type, uint32_t address, uint32_t data) {
    if (!allowed_power || !allowed_safety)
        ++effects_after_loss;
    ++programs;
    /* Cortex-M's data pointer is 32-bit. This fixture uses the known constant
     * 0x5a input instead of dereferencing a truncated host stack pointer.
     * Hold the write behind the simulated ICACHE line until invalidation runs. */
    (void)type;
    (void)data;
    pending_write = true;
    pending_write_address = address;
    if (programs == lose_after)
        lose();
    return HAL_OK;
}

#include "cota-native-effects.inc"

static void defaults(void) {
    programs = erases = unlocks = locks = invalidations = effects_after_loss = 0U;
    allowed_power = allowed_safety = true;
    lose_at_unlock = false;
    fail_invalidate = false;
    pending_write = false;
    pending_write_address = 0U;
    lose_after = UINT32_MAX;
}
#define EXPECT(c)                                                                                  \
    do {                                                                                           \
        if (!(c)) {                                                                                \
            fprintf(stderr, "FAIL native line %d: %s\n", __LINE__, #c);                            \
            return 1;                                                                              \
        }                                                                                          \
    } while (0)

int main(void) {
    void *mapping = VirtualAlloc((void *)(uintptr_t)COMPANION_U5_OTA_FLASH_START,
                                 COMPANION_U5_OTA_FLASH_END - COMPANION_U5_OTA_FLASH_START,
                                 MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    EXPECT(mapping == (void *)(uintptr_t)COMPANION_U5_OTA_FLASH_START);
    uint8_t bytes[128];
    memset(bytes, 0x5a, sizeof(bytes));
    unsigned cases = 0U;
    for (loss_mode = 0U; loss_mode < 2U; ++loss_mode) {
        for (unsigned boundary = 0U; boundary <= 9U; ++boundary) {
            defaults();
            memset((void *)(uintptr_t)COMPANION_U5_OTA_SECONDARY_START, 0xff, sizeof(bytes));
            if (boundary == 0U)
                lose();
            else if (boundary == 1U)
                lose_at_unlock = true;
            else
                lose_after = boundary - 1U;
            EXPECT(!program(NULL, COMPANION_U5_OTA_SECONDARY_START, bytes, sizeof(bytes)));
            EXPECT(programs == (boundary < 2U ? 0U : boundary - 1U));
            EXPECT(locks == (boundary == 0U ? 0U : 1U) && effects_after_loss == 0U);
            ++cases;
        }
        for (unsigned boundary = 0U; boundary <= 3U; ++boundary) {
            defaults();
            if (boundary == 0U)
                lose();
            else if (boundary == 1U)
                lose_at_unlock = true;
            else
                lose_after = boundary - 1U;
            EXPECT(!erase_pages(NULL, COTA_FLASH_BANK2_START - COMPANION_U5_OTA_FLASH_PAGE_BYTES,
                                2U * COMPANION_U5_OTA_FLASH_PAGE_BYTES));
            EXPECT(erases == (boundary < 2U ? 0U : boundary - 1U));
            EXPECT(locks == (boundary == 0U ? 0U : 1U) && effects_after_loss == 0U);
            ++cases;
        }
    }
    defaults();
    memset((void *)(uintptr_t)COMPANION_U5_OTA_SECONDARY_START, 0xff, sizeof(bytes));
    EXPECT(program(NULL, COMPANION_U5_OTA_SECONDARY_START, bytes, sizeof(bytes)) &&
           programs == 8U && invalidations == 8U && locks == 1U);
    defaults();
    memset((void *)(uintptr_t)COMPANION_U5_OTA_SECONDARY_START, 0xff, sizeof(bytes));
    fail_invalidate = true;
    EXPECT(!program(NULL, COMPANION_U5_OTA_SECONDARY_START, bytes, sizeof(bytes)) &&
           programs == 1U && invalidations == 1U && locks == 1U);
    defaults();
    EXPECT(erase_pages(NULL, COTA_FLASH_BANK2_START - COMPANION_U5_OTA_FLASH_PAGE_BYTES,
                       2U * COMPANION_U5_OTA_FLASH_PAGE_BYTES) &&
           erases == 2U && invalidations == 2U && locks == 1U);
    defaults();
    fail_invalidate = true;
    EXPECT(!erase_pages(NULL, COTA_FLASH_BANK2_START - COMPANION_U5_OTA_FLASH_PAGE_BYTES,
                        2U * COMPANION_U5_OTA_FLASH_PAGE_BYTES) &&
           erases == 1U && invalidations == 1U && locks == 1U);
    EXPECT(VirtualFree(mapping, 0U, MEM_RELEASE) != 0);
    printf("PASS: exact U5 native functions %u power/safety loss boundaries, 2 nominal controls; "
           "Flash lock restored\n",
           cases);
    return 0;
}
