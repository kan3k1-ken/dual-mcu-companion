#include "stm32u5xx_hal.h"
#include "u5_cota_deployment_target.c"

#include <assert.h>
#include <stdio.h>
#include <windows.h>

deployment_flash_fixture_t native_flash;
deployment_scb_fixture_t native_scb;
static uint8_t corrupted_witness[288];

static bool read_corrupted_witness(void *context, uint8_t slot, uint8_t record[288]) {
    (void)context;
    assert(slot < 2U);
    memcpy(record, corrupted_witness, 288U);
    return true;
}

static void protection_nominal(void) {
    memset(&native_flash, 0, sizeof(native_flash));
    native_flash.OPTR = OB_RDP_LEVEL_1;
    native_flash.WRP1AR = 15U << FLASH_WRP1AR_WRP1A_PEND_Pos;
    native_flash.WRP1BR = 127U;
    native_flash.NSBOOTADD0R = COMPANION_U5_OTA_BOOTLOADER_START;
    native_flash.NSBOOTADD1R = COMPANION_U5_OTA_BOOTLOADER_START;
    native_flash.NSCR = FLASH_NSCR_OPTLOCK;
    native_scb.VTOR = RELEASE_VECTOR_ADDRESS;
    *(uint16_t *)(uintptr_t)FLASHSIZE_BASE = 2048U;
}

static void reject_native(void) {
    native_protection_t state = {0};
    assert(!read_protection(&state));
    companion_u5_cota_trust_snapshot_t initial = {0};
    assert(!companion_u5_cota_deployment_target_initial_trust(&initial));
    companion_u5_cota_deployment_facts_t facts;
    memset(&facts, 0xff, sizeof(facts));
    assert(!read_facts(NULL, &facts));
    assert(!facts.release_protected);
    for (size_t i = 0U; i < sizeof(facts.uid); ++i)
        assert(facts.uid[i] == 0U);
    for (size_t i = 0U; i < sizeof(facts.boot_root); ++i)
        assert(facts.boot_root[i] == 0U);
}

int main(int argc, char **argv) {
    assert(argc == 2 || argc == 3);
    void *boot_memory =
        VirtualAlloc((void *)(uintptr_t)COMPANION_U5_OTA_BOOTLOADER_START,
                     COMPANION_U5_OTA_BOOTLOADER_BYTES, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    void *uid_memory = VirtualAlloc((void *)(uintptr_t)UINT32_C(0x0BFA0000), 65536U,
                                    MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    assert(boot_memory == (void *)(uintptr_t)COMPANION_U5_OTA_BOOTLOADER_START);
    assert(uid_memory == (void *)(uintptr_t)UINT32_C(0x0BFA0000));
    FILE *boot_file = fopen(argv[1], "rb");
    assert(boot_file != NULL);
    assert(fread(boot_memory, 1U, RELEASE_BOOT_BYTES, boot_file) == RELEASE_BOOT_BYTES);
    assert(fgetc(boot_file) == EOF);
    assert(fclose(boot_file) == 0);
    uint8_t *uid = (uint8_t *)(uintptr_t)UID_BASE;
    for (size_t i = 0U; i < 12U; ++i)
        uid[i] = (uint8_t)(i + 1U);
    protection_nominal();
    native_protection_t state = {0};
    assert(read_protection(&state));
    uint8_t hash[32];
    assert(hash_volatile(boot_memory, RELEASE_BOOT_BYTES, hash));
    assert(memcmp(hash, release_boot_hash, 32U) == 0);

    if (argc == 3) {
        assert(strcmp(argv[2], "production-bound") == 0);
        memcpy(uid, deployment_witnesses[0] + 16U, 12U);
        assert(memcmp(deployment_witnesses[0], deployment_witnesses[1], 288U) == 0);
        assert(companion_u5_cota_deployment_target_init());
        assert(startup_attempted && boot_authenticated && deployment.authenticated);
        bool physical = false, security = false;
        for (unsigned i = 0U; i < 32U; ++i) {
            assert(companion_u5_cota_deployment_target_read(NULL, 7U, i, &physical, &security));
            assert(physical && security);
        }
        companion_u5_cota_deployment_config_t config = deployment.config;
        config.read_witness = read_corrupted_witness;
        companion_u5_cota_deployment_t damaged;
        for (unsigned i = 0U; i < 288U; ++i) {
            memcpy(corrupted_witness, deployment_witnesses[0], 288U);
            corrupted_witness[i] ^= 1U;
            assert(!companion_u5_cota_deployment_init(&damaged, &config));
        }
        memset(corrupted_witness, 0, sizeof(corrupted_witness));
        assert(!companion_u5_cota_deployment_init(&damaged, &config));
        uid[0] ^= 1U;
        assert(!companion_u5_cota_deployment_target_read(NULL, 7U, 0U, &physical, &security));
        assert(!physical && !security);
        uid[0] ^= 1U;
        assert(companion_u5_cota_deployment_target_read(NULL, 7U, 0U, &physical, &security));
        native_flash.OPTR = OB_RDP_LEVEL_0;
        assert(!companion_u5_cota_deployment_target_read(NULL, 7U, 0U, &physical, &security));
        assert(!physical && !security);
        assert(VirtualFree(boot_memory, 0U, MEM_RELEASE));
        assert(VirtualFree(uid_memory, 0U, MEM_RELEASE));
        puts("PASS U5 issued production witness/TinyCrypt: native target accepts exact UID, "
             "rejects288 corruptions/zero/live UID/security; desktop register fixtures only");
        return 0;
    }

    /* Actual production boot/root reads succeed; the synthetic UID differs
     * from the issued witness and must deny. No fake signature path. */
    assert(!companion_u5_cota_deployment_target_init());
    assert(startup_attempted && boot_authenticated && !deployment.authenticated);
    bool physical = true;
    bool security = true;
    assert(!companion_u5_cota_deployment_target_read(NULL, 7U, 0U, &physical, &security));
    assert(!physical && !security);
    companion_u5_cota_deployment_facts_t facts = {0};
    assert(read_facts(NULL, &facts));
    assert(facts.release_protected && memcmp(facts.uid, uid, 12U) == 0);
    assert(memcmp(facts.boot_root, deployment.config.u5_root, 32U) == 0);
    companion_u5_cota_commission_observation_t observation = {0};
    assert(companion_u5_cota_deployment_target_observe(&observation));
    assert(observation.native[0] == OB_RDP_LEVEL_1 && observation.native[8] == 1U &&
           observation.native[9] == 1U && observation.native[7] == 2048U);
    assert(memcmp(observation.uid, uid, 12U) == 0);
    assert(memcmp(observation.boot_hash, release_boot_hash, 32U) == 0);
    assert(memcmp(observation.boot_root, deployment.config.u5_root, 32U) == 0);
    assert(memcmp(observation.cota_root, deployment.config.cota_root, 32U) == 0);
    /* Diagnostics show refusal accurately; they never change admission. */
    native_flash.OPTR = OB_RDP_LEVEL_0;
    assert(companion_u5_cota_deployment_target_observe(&observation));
    assert(observation.native[0] == OB_RDP_LEVEL_0 && observation.native[8] == 0U &&
           observation.native[9] == 1U);
    assert(!deployment.authenticated);
    native_flash.OPTR |= FLASH_OPTR_TZEN;
    assert(!companion_u5_cota_deployment_target_observe(&observation));
    assert(!companion_u5_cota_deployment_target_observe(NULL));
    protection_nominal();
    uint8_t key[65];
    assert(read_key(NULL, key));
    assert(hash_volatile(key, sizeof(key), hash));
    assert(memcmp(hash, deployment.config.cota_root, 32U) == 0);
    companion_u5_cota_trust_snapshot_t initial = {0};
    assert(companion_u5_cota_deployment_target_initial_trust(&initial));
    assert(strcmp(initial.environment, "release") == 0 && initial.epoch == 0U);
    assert(initial.keys[0].enabled && !initial.keys[1].enabled);
    assert(memcmp(initial.keys[0].id, deployment.config.cota_root, 32U) == 0);
    assert(memcmp(initial.keys[0].public_key, key, 65U) == 0);
    assert(!deployment.authenticated); /* Initial roots never fabricate a pair witness. */
    assert(!companion_u5_cota_deployment_target_initial_trust(NULL));

    for (uint32_t page = 0U; page < 16U; ++page) {
        protection_nominal();
        native_flash.WRP1AR = page == 0U ? 127U : (page - 1U) << 16U;
        native_flash.WRP1BR = page == 15U ? 127U : (15U << 16U) | (page + 1U);
        reject_native();
    }
    protection_nominal();
    native_flash.WRP1AR = (7U << 16U);
    native_flash.WRP1BR = (15U << 16U) | 8U;
    assert(read_protection(&state));
    native_flash.WRP1BR |= FLASH_WRP1BR_UNLOCK;
    reject_native();
    protection_nominal();
    native_flash.WRP1AR |= FLASH_WRP1AR_UNLOCK;
    reject_native();
    const uint32_t rejected_rdp[] = {OB_RDP_LEVEL_0, OB_RDP_LEVEL_0_5, 0U, 0xffU};
    for (size_t i = 0U; i < sizeof(rejected_rdp) / sizeof(rejected_rdp[0]); ++i) {
        protection_nominal();
        native_flash.OPTR = rejected_rdp[i];
        reject_native();
    }
    protection_nominal();
    native_flash.OPTR |= FLASH_OPTR_TZEN;
    reject_native();
    protection_nominal();
    native_flash.OPTR |= FLASH_OPTR_SWAP_BANK;
    reject_native();
    protection_nominal();
    native_flash.SECBOOTADD0R = FLASH_SECBOOTADD0R_BOOT_LOCK;
    assert(read_protection(&state));
    protection_nominal();
    native_flash.NSCR = 0U;
    reject_native();
    protection_nominal();
    native_flash.NSBOOTADD0R = RELEASE_VECTOR_ADDRESS;
    reject_native();
    protection_nominal();
    native_flash.NSBOOTADD1R = UINT32_C(0x1fff0000);
    reject_native();
    protection_nominal();
    native_scb.VTOR = COMPANION_U5_OTA_BOOTLOADER_START;
    reject_native();
    protection_nominal();
    *(uint16_t *)(uintptr_t)FLASHSIZE_BASE = 1024U;
    reject_native();
    protection_nominal();
    *(uint16_t *)(uintptr_t)FLASHSIZE_BASE = 0U;
    reject_native();
    protection_nominal();
    *(uint16_t *)(uintptr_t)FLASHSIZE_BASE = UINT16_MAX;
    reject_native();
    protection_nominal();
    native_flash.OPTR = OB_RDP_LEVEL_2;
    assert(read_protection(&state));
    assert(!companion_u5_cota_deployment_target_initial_trust(&initial));

    /* Fresh native root bytes are not replaced by the cached startup hash. */
    protection_nominal();
    for (size_t i = 0U; i < RELEASE_BOOT_KEY_BYTES; ++i) {
        uint8_t *byte = (uint8_t *)(uintptr_t)RELEASE_BOOT_KEY_ADDRESS + i;
        *byte ^= 1U;
        assert(!companion_u5_cota_deployment_target_initial_trust(&initial));
        assert(read_facts(NULL, &facts));
        assert(memcmp(facts.boot_root, deployment.config.u5_root, 32U) != 0);
        *byte ^= 1U;
    }
    /* Every boot byte is covered by the startup digest. */
    uint8_t *boot = boot_memory;
    for (size_t i = 0U; i < RELEASE_BOOT_BYTES; i += 128U) {
        boot[i] ^= 1U;
        assert(!companion_u5_cota_deployment_target_initial_trust(&initial));
        assert(hash_volatile(boot, RELEASE_BOOT_BYTES, hash));
        assert(memcmp(hash, release_boot_hash, 32U) != 0);
        assert(companion_u5_cota_deployment_target_observe(&observation));
        assert(observation.native[9] == 0U && memcmp(observation.boot_hash, hash, 32U) == 0);
        boot[i] ^= 1U;
    }
    assert(!read_witness(NULL, 2U, (uint8_t[288]){0}));
    assert(!read_witness(NULL, 0U, NULL));
    assert(!read_key(NULL, NULL));
    assert(!read_facts(NULL, NULL));
    assert(VirtualFree(boot_memory, 0U, MEM_RELEASE));
    assert(VirtualFree(uid_memory, 0U, MEM_RELEASE));
    puts("PASS U5 exact target/CMSIS: boot pin, actual public roots, wrong-UID refusal, "
         "16 WRP gaps, native protection negatives, 91 live root corruptions and boot digest "
         "faults; "
         "desktop register/Flash fixtures only, no physical security claim");
    return 0;
}
