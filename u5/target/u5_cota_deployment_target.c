#include "u5_cota_deployment_target.h"

#include "stm32u5xx_hal.h"
#include "u5_ota_partitions.h"

#include <string.h>
#include <tinycrypt/constants.h>
#include <tinycrypt/sha256.h>

/* Release MCUboot from checkpoint 92f6e3f, including its Flash load data. */
#define RELEASE_BOOT_BYTES 24080U
#define RELEASE_BOOT_KEY_ADDRESS UINT32_C(0x08005688)
#define RELEASE_BOOT_KEY_BYTES 91U
#define RELEASE_VECTOR_ADDRESS UINT32_C(0x08020200)

/* Public source does not include device-issued deployment authorization. */
static const uint8_t deployment_witnesses[2][288] = {{0}};
static const uint8_t release_cota_key[65] = {
    0x04U, 0x87U, 0xe1U, 0xbcU, 0xf0U, 0x22U, 0x65U, 0xe1U, 0x2bU, 0xc8U, 0x21U, 0x5cU, 0x88U,
    0x31U, 0x0cU, 0x66U, 0xdeU, 0x48U, 0xcdU, 0x62U, 0x13U, 0x3aU, 0x0dU, 0x4aU, 0xffU, 0x2aU,
    0x8aU, 0x45U, 0x47U, 0xbaU, 0x5dU, 0xadU, 0x7fU, 0xa3U, 0x19U, 0xd4U, 0x79U, 0x09U, 0x4cU,
    0x2dU, 0x5fU, 0x91U, 0x53U, 0xb3U, 0x9cU, 0xa0U, 0xf4U, 0x88U, 0x45U, 0x7cU, 0x89U, 0xefU,
    0xc6U, 0x6fU, 0x16U, 0x8eU, 0xe6U, 0x44U, 0x4dU, 0x82U, 0xfcU, 0xffU, 0x4cU, 0xe1U, 0x4eU};

static const uint8_t release_boot_hash[32] = {
    0x72U, 0x2bU, 0x90U, 0x78U, 0xd8U, 0xf6U, 0x91U, 0xa6U, 0x20U, 0xd2U, 0xabU,
    0xddU, 0x5bU, 0xefU, 0x36U, 0x14U, 0x0fU, 0xaeU, 0x20U, 0x5aU, 0x32U, 0x48U,
    0x5bU, 0xfaU, 0x25U, 0x68U, 0x4eU, 0xdbU, 0xf2U, 0x8cU, 0x78U, 0xa9U};

static companion_u5_cota_deployment_t deployment;
static bool startup_attempted;
static bool boot_authenticated;

typedef struct {
    uint32_t optr;
    uint32_t wrp_a;
    uint32_t wrp_b;
    uint32_t boot0;
    uint32_t boot1;
    uint32_t option_lock;
    uint32_t vector;
    uint16_t flash_kb;
} native_protection_t;

static bool read_protection(native_protection_t *state) {
    state->optr = FLASH->OPTR;
    /* This application is the reviewed non-TrustZone port. Do not access
     * secure-only registers if a different security architecture is active. */
    if ((state->optr & (FLASH_OPTR_TZEN | FLASH_OPTR_SWAP_BANK)) != 0U) {
        return false;
    }
    state->wrp_a = FLASH->WRP1AR;
    state->wrp_b = FLASH->WRP1BR;
    state->boot0 = FLASH->NSBOOTADD0R;
    state->boot1 = FLASH->NSBOOTADD1R;
    state->option_lock = FLASH->NSCR & FLASH_NSCR_OPTLOCK;
    state->vector = SCB->VTOR;
    state->flash_kb = *(const volatile uint16_t *)(uintptr_t)FLASHSIZE_BASE;
    uint32_t rdp = state->optr & FLASH_OPTR_RDP;
    /* RM0456 4/Table 25: either BOOT0 selection must enter the same protected
     * MCUboot. BOOT_LOCK is a TrustZone-only option, not an NTZ predicate. */
    if ((rdp != OB_RDP_LEVEL_1 && rdp != OB_RDP_LEVEL_2) || state->option_lock == 0U ||
        state->vector != RELEASE_VECTOR_ADDRESS || state->flash_kb != 2048U ||
        (state->boot0 & FLASH_NSBOOTADD0R_NSBOOTADD0) != COMPANION_U5_OTA_BOOTLOADER_START ||
        (state->boot1 & FLASH_NSBOOTADD1R_NSBOOTADD1) != COMPANION_U5_OTA_BOOTLOADER_START) {
        return false;
    }
    /* The pinned HAL defines UNLOCK=0 as locked, and inclusive page endpoints.
     * Accept either locked range, or their union, only if all boot pages fit. */
    for (uint32_t page = 0U;
         page < COMPANION_U5_OTA_BOOTLOADER_BYTES / COMPANION_U5_OTA_FLASH_PAGE_BYTES; ++page) {
        uint32_t a_start = state->wrp_a & FLASH_WRP1AR_WRP1A_PSTRT;
        uint32_t a_end = (state->wrp_a & FLASH_WRP1AR_WRP1A_PEND) >> FLASH_WRP1AR_WRP1A_PEND_Pos;
        uint32_t b_start = state->wrp_b & FLASH_WRP1BR_WRP1B_PSTRT;
        uint32_t b_end = (state->wrp_b & FLASH_WRP1BR_WRP1B_PEND) >> FLASH_WRP1BR_WRP1B_PEND_Pos;
        bool a = (state->wrp_a & FLASH_WRP1AR_UNLOCK) == 0U && page >= a_start && page <= a_end;
        bool b = (state->wrp_b & FLASH_WRP1BR_UNLOCK) == 0U && page >= b_start && page <= b_end;
        if (!a && !b) {
            return false;
        }
    }
    return true;
}

static bool same_protection(const native_protection_t *left, const native_protection_t *right) {
    return left->optr == right->optr && left->wrp_a == right->wrp_a &&
           left->wrp_b == right->wrp_b && left->boot0 == right->boot0 &&
           left->boot1 == right->boot1 && left->option_lock == right->option_lock &&
           left->vector == right->vector && left->flash_kb == right->flash_kb;
}

static bool hash_volatile(const volatile uint8_t *bytes, size_t count, uint8_t digest[32]) {
    struct tc_sha256_state_struct sha;
    uint8_t block[128];
    if (tc_sha256_init(&sha) != TC_CRYPTO_SUCCESS) {
        return false;
    }
    for (size_t offset = 0U; offset < count;) {
        size_t remaining = count - offset;
        size_t n = remaining < sizeof(block) ? remaining : sizeof(block);
        for (size_t i = 0U; i < n; ++i) {
            block[i] = bytes[offset + i];
        }
        if (tc_sha256_update(&sha, block, n) != TC_CRYPTO_SUCCESS) {
            return false;
        }
        offset += n;
    }
    return tc_sha256_final(digest, &sha) == TC_CRYPTO_SUCCESS;
}

static bool read_facts(void *context, companion_u5_cota_deployment_facts_t *facts) {
    native_protection_t before = {0};
    native_protection_t after = {0};
    (void)context;
    if (facts == NULL) {
        return false;
    }
    memset(facts, 0, sizeof(*facts));
    if (!boot_authenticated || !read_protection(&before)) {
        return false;
    }
    const volatile uint8_t *uid = (const volatile uint8_t *)(uintptr_t)UID_BASE;
    for (size_t i = 0U; i < sizeof(facts->uid); ++i) {
        facts->uid[i] = uid[i];
    }
    if (!hash_volatile((const volatile uint8_t *)(uintptr_t)RELEASE_BOOT_KEY_ADDRESS,
                       RELEASE_BOOT_KEY_BYTES, facts->boot_root) ||
        !read_protection(&after) || !same_protection(&before, &after)) {
        memset(facts, 0, sizeof(*facts));
        return false;
    }
    facts->release_protected = true;
    return true;
}

static bool read_witness(void *context, uint8_t slot, uint8_t record[288]) {
    (void)context;
    if (slot >= COMPANION_U5_COTA_DEPLOYMENT_SLOTS || record == NULL) {
        return false;
    }
    const volatile uint8_t *source = deployment_witnesses[slot];
    for (size_t i = 0U; i < COMPANION_U5_COTA_DEPLOYMENT_BYTES; ++i) {
        record[i] = source[i];
    }
    return true;
}

static bool read_key(void *context, uint8_t key[65]) {
    (void)context;
    if (key == NULL) {
        return false;
    }
    const volatile uint8_t *source = release_cota_key;
    for (size_t i = 0U; i < sizeof(release_cota_key); ++i) {
        key[i] = source[i];
    }
    return true;
}

bool companion_u5_cota_deployment_target_init(void) {
    native_protection_t before = {0};
    native_protection_t after = {0};
    uint8_t boot_hash[32];
    if (startup_attempted) {
        return deployment.authenticated;
    }
    startup_attempted = true;
    if (!read_protection(&before) ||
        !hash_volatile((const volatile uint8_t *)(uintptr_t)COMPANION_U5_OTA_BOOTLOADER_START,
                       RELEASE_BOOT_BYTES, boot_hash) ||
        memcmp(boot_hash, release_boot_hash, sizeof(boot_hash)) != 0 || !read_protection(&after) ||
        !same_protection(&before, &after)) {
        return false;
    }
    boot_authenticated = true;
    const companion_u5_cota_deployment_config_t config = {
        .context = NULL,
        .read_facts = read_facts,
        .read_witness = read_witness,
        .read_key = read_key,
        .cota_root = {0xdeU, 0xfeU, 0x08U, 0x2bU, 0xa1U, 0xc2U, 0xf2U, 0x31U, 0xbeU, 0xd3U, 0xf2U,
                      0xb6U, 0x68U, 0x90U, 0xf7U, 0x91U, 0x34U, 0x09U, 0x9fU, 0xdeU, 0xc8U, 0xfcU,
                      0x0aU, 0xd5U, 0xe8U, 0x76U, 0xfcU, 0x9eU, 0x27U, 0xd7U, 0xeeU, 0x1cU},
        .u5_root = {0x9dU, 0x73U, 0xbfU, 0x0dU, 0xd5U, 0x86U, 0xeeU, 0x84U, 0x80U, 0x52U, 0x81U,
                    0x08U, 0x29U, 0xd2U, 0xd9U, 0xa0U, 0x38U, 0x32U, 0x60U, 0xb0U, 0x4dU, 0xf7U,
                    0xc5U, 0x8bU, 0x06U, 0x52U, 0x5eU, 0xbfU, 0xb8U, 0x68U, 0x00U, 0xa7U},
        .s3_root = {0x74U, 0x3cU, 0xdfU, 0x83U, 0x63U, 0xe0U, 0xc7U, 0xceU, 0x8cU, 0x82U, 0x6dU,
                    0x6eU, 0xccU, 0x36U, 0xd0U, 0x76U, 0x0bU, 0x58U, 0x85U, 0x21U, 0x54U, 0x43U,
                    0x43U, 0xb4U, 0xa7U, 0x74U, 0x23U, 0x58U, 0x71U, 0xaaU, 0x2cU, 0x70U}};
    return companion_u5_cota_deployment_init(&deployment, &config);
}

bool companion_u5_cota_deployment_target_initial_trust(
    companion_u5_cota_trust_snapshot_t *initial) {
    native_protection_t before = {0}, after = {0};
    uint8_t boot_hash[32];
    companion_u5_cota_trust_snapshot_t candidate = {
        .environment = "release",
        .keys = {{.id_bytes = COMPANION_U5_COTA_HASH_BYTES, .enabled = true}}};
    if (initial == NULL || !read_protection(&before) ||
        (before.optr & FLASH_OPTR_RDP) != OB_RDP_LEVEL_1 ||
        !hash_volatile((const volatile uint8_t *)(uintptr_t)COMPANION_U5_OTA_BOOTLOADER_START,
                       RELEASE_BOOT_BYTES, boot_hash) ||
        memcmp(boot_hash, release_boot_hash, sizeof(boot_hash)) != 0 ||
        !hash_volatile(release_cota_key, sizeof(release_cota_key), candidate.keys[0].id) ||
        !read_protection(&after) || !same_protection(&before, &after))
        return false;
    memcpy(candidate.keys[0].public_key, release_cota_key, sizeof(release_cota_key));
    *initial = candidate;
    return true;
}

bool companion_u5_cota_deployment_target_observe(
    companion_u5_cota_commission_observation_t *observation) {
    native_protection_t before = {0}, after = {0};
    bool protected;
    if (observation == NULL) {
        return false;
    }
    /* Preserve the non-TrustZone architecture guard before other Flash registers. */
    if ((FLASH->OPTR & (FLASH_OPTR_TZEN | FLASH_OPTR_SWAP_BANK)) != 0U) {
        return false;
    }
    protected = read_protection(&before);
    if (!hash_volatile((const volatile uint8_t *)(uintptr_t)COMPANION_U5_OTA_BOOTLOADER_START,
                       RELEASE_BOOT_BYTES, observation->boot_hash) ||
        !hash_volatile((const volatile uint8_t *)(uintptr_t)RELEASE_BOOT_KEY_ADDRESS,
                       RELEASE_BOOT_KEY_BYTES, observation->boot_root) ||
        !hash_volatile(release_cota_key, sizeof(release_cota_key), observation->cota_root)) {
        return false;
    }
    const volatile uint8_t *uid = (const volatile uint8_t *)(uintptr_t)UID_BASE;
    for (size_t i = 0U; i < sizeof(observation->uid); ++i) {
        observation->uid[i] = uid[i];
    }
    (void)read_protection(&after);
    if (!same_protection(&before, &after)) {
        return false;
    }
    const uint32_t native[10] = {
        before.optr,
        before.wrp_a,
        before.wrp_b,
        before.boot0,
        before.boot1,
        before.option_lock,
        before.vector,
        before.flash_kb,
        protected ? 1U : 0U,
        memcmp(observation->boot_hash, release_boot_hash, sizeof(release_boot_hash)) == 0 ? 1U
                                                                                          : 0U};
    memcpy(observation->native, native, sizeof(native));
    return true;
}

bool companion_u5_cota_deployment_target_read(void *context, uint32_t transaction, uint32_t now_ms,
                                              bool *physical_binding_verified,
                                              bool *release_security_verified) {
    (void)context;
    return companion_u5_cota_deployment_read(&deployment, transaction, now_ms,
                                             physical_binding_verified, release_security_verified);
}
