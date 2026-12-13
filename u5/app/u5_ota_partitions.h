#ifndef U5_OTA_PARTITIONS_H
#define U5_OTA_PARTITIONS_H

#include <stdint.h>

#define COMPANION_U5_OTA_FLASH_START 0x08000000UL
#define COMPANION_U5_OTA_FLASH_BYTES (2UL * 1024UL * 1024UL)
#define COMPANION_U5_OTA_FLASH_END (COMPANION_U5_OTA_FLASH_START + COMPANION_U5_OTA_FLASH_BYTES)
#define COMPANION_U5_OTA_FLASH_PAGE_BYTES 0x2000UL
#define COMPANION_U5_OTA_FLASH_PROGRAM_BYTES 16UL

#define COMPANION_U5_OTA_BOOTLOADER_START COMPANION_U5_OTA_FLASH_START
#define COMPANION_U5_OTA_BOOTLOADER_BYTES (128UL * 1024UL)
#define COMPANION_U5_OTA_PRIMARY_START                                                             \
    (COMPANION_U5_OTA_BOOTLOADER_START + COMPANION_U5_OTA_BOOTLOADER_BYTES)
#define COMPANION_U5_OTA_PRIMARY_BYTES (832UL * 1024UL)
#define COMPANION_U5_OTA_SECONDARY_START                                                           \
    (COMPANION_U5_OTA_PRIMARY_START + COMPANION_U5_OTA_PRIMARY_BYTES)
#define COMPANION_U5_OTA_SECONDARY_BYTES (832UL * 1024UL)
#define COMPANION_U5_OTA_SCRATCH_START                                                             \
    (COMPANION_U5_OTA_SECONDARY_START + COMPANION_U5_OTA_SECONDARY_BYTES)
#define COMPANION_U5_OTA_SCRATCH_BYTES (64UL * 1024UL)
#define COMPANION_U5_OTA_PERSISTENT_START                                                          \
    (COMPANION_U5_OTA_SCRATCH_START + COMPANION_U5_OTA_SCRATCH_BYTES)
#define COMPANION_U5_OTA_PERSISTENT_BYTES (128UL * 1024UL)
#define COMPANION_U5_OTA_RESERVED_START                                                            \
    (COMPANION_U5_OTA_PERSISTENT_START + COMPANION_U5_OTA_PERSISTENT_BYTES)
#define COMPANION_U5_OTA_RESERVED_BYTES (64UL * 1024UL)
#define COMPANION_U5_COTA_INSTALL_JOURNAL_START COMPANION_U5_OTA_RESERVED_START
#define COMPANION_U5_COTA_INSTALL_JOURNAL_BYTES (48UL * 1024UL)

#define COMPANION_U5_PROFILE_PERSISTENT_SLOT0_START COMPANION_U5_OTA_PERSISTENT_START
#define COMPANION_U5_PROFILE_PERSISTENT_SLOT1_START                                                \
    (COMPANION_U5_PROFILE_PERSISTENT_SLOT0_START + COMPANION_U5_OTA_FLASH_PAGE_BYTES)
#define COMPANION_U5_OTA_ROLLBACK_SLOT0_START                                                      \
    (COMPANION_U5_PROFILE_PERSISTENT_SLOT1_START + COMPANION_U5_OTA_FLASH_PAGE_BYTES)
#define COMPANION_U5_OTA_ROLLBACK_SLOT1_START                                                      \
    (COMPANION_U5_OTA_ROLLBACK_SLOT0_START + COMPANION_U5_OTA_FLASH_PAGE_BYTES)
#define COMPANION_U5_OTA_TRUST_SLOT0_START                                                         \
    (COMPANION_U5_OTA_ROLLBACK_SLOT1_START + COMPANION_U5_OTA_FLASH_PAGE_BYTES)
#define COMPANION_U5_OTA_TRUST_SLOT1_START                                                         \
    (COMPANION_U5_OTA_TRUST_SLOT0_START + COMPANION_U5_OTA_FLASH_PAGE_BYTES)
#define COMPANION_U5_OTA_ADMISSION_SLOT0_START                                                     \
    (COMPANION_U5_OTA_TRUST_SLOT1_START + COMPANION_U5_OTA_FLASH_PAGE_BYTES)
#define COMPANION_U5_OTA_ADMISSION_SLOT1_START                                                     \
    (COMPANION_U5_OTA_ADMISSION_SLOT0_START + COMPANION_U5_OTA_FLASH_PAGE_BYTES)
#define COMPANION_U5_COTA_PAIR_SLOT0_START                                                         \
    (COMPANION_U5_OTA_ADMISSION_SLOT1_START + COMPANION_U5_OTA_FLASH_PAGE_BYTES)
#define COMPANION_U5_COTA_PAIR_SLOT1_START                                                         \
    (COMPANION_U5_COTA_PAIR_SLOT0_START + COMPANION_U5_OTA_FLASH_PAGE_BYTES)
#define COMPANION_U5_PROFILE_LEGACY_SLOT0_START (COMPANION_U5_OTA_RESERVED_START + 48UL * 1024UL)
#define COMPANION_U5_PROFILE_LEGACY_SLOT1_START                                                    \
    (COMPANION_U5_PROFILE_LEGACY_SLOT0_START + COMPANION_U5_OTA_FLASH_PAGE_BYTES)

_Static_assert(COMPANION_U5_OTA_RESERVED_START + COMPANION_U5_OTA_RESERVED_BYTES ==
                   COMPANION_U5_OTA_FLASH_END,
               "U5 OTA partitions must exactly cover Flash");
_Static_assert(COMPANION_U5_OTA_SECONDARY_BYTES % COMPANION_U5_OTA_FLASH_PAGE_BYTES == 0U,
               "U5 OTA secondary must be page aligned");
_Static_assert(COMPANION_U5_PROFILE_PERSISTENT_SLOT1_START + COMPANION_U5_OTA_FLASH_PAGE_BYTES <=
                   COMPANION_U5_OTA_RESERVED_START,
               "U5 profile slots must stay inside Persistent");
_Static_assert(COMPANION_U5_OTA_ROLLBACK_SLOT0_START == 0x081D4000UL &&
                   COMPANION_U5_OTA_ROLLBACK_SLOT1_START == 0x081D6000UL,
               "U5 rollback-counter pages changed");
_Static_assert(COMPANION_U5_OTA_ROLLBACK_SLOT1_START + COMPANION_U5_OTA_FLASH_PAGE_BYTES <=
                   COMPANION_U5_OTA_RESERVED_START,
               "U5 rollback-counter slots must stay inside Persistent");
_Static_assert(COMPANION_U5_OTA_TRUST_SLOT0_START == 0x081D8000UL &&
                   COMPANION_U5_OTA_TRUST_SLOT1_START == 0x081DA000UL,
               "U5 COTA trust slots changed");
_Static_assert(COMPANION_U5_OTA_TRUST_SLOT1_START + COMPANION_U5_OTA_FLASH_PAGE_BYTES <=
                   COMPANION_U5_OTA_RESERVED_START,
               "U5 COTA trust slots must stay inside Persistent");
_Static_assert(COMPANION_U5_OTA_ADMISSION_SLOT0_START == 0x081DC000UL &&
                   COMPANION_U5_OTA_ADMISSION_SLOT1_START == 0x081DE000UL,
               "U5 COTA admission slots changed");
_Static_assert(COMPANION_U5_OTA_ADMISSION_SLOT1_START + COMPANION_U5_OTA_FLASH_PAGE_BYTES <=
                   COMPANION_U5_OTA_RESERVED_START,
               "U5 COTA admission slots must stay inside Persistent");
_Static_assert(COMPANION_U5_PROFILE_LEGACY_SLOT0_START == 0x081FC000UL &&
                   COMPANION_U5_PROFILE_LEGACY_SLOT1_START == 0x081FE000UL,
               "U5 legacy profile addresses changed");
_Static_assert(COMPANION_U5_COTA_PAIR_SLOT0_START == 0x081E0000UL &&
                   COMPANION_U5_COTA_PAIR_SLOT1_START == 0x081E2000UL &&
                   COMPANION_U5_COTA_PAIR_SLOT1_START + COMPANION_U5_OTA_FLASH_PAGE_BYTES <=
                       COMPANION_U5_OTA_RESERVED_START,
               "U5 pair records must occupy distinct free Persistent pages after Admission");
_Static_assert(COMPANION_U5_PROFILE_LEGACY_SLOT1_START + COMPANION_U5_OTA_FLASH_PAGE_BYTES ==
                   COMPANION_U5_OTA_FLASH_END,
               "U5 legacy profile pages must remain at the Flash tail");
_Static_assert(COMPANION_U5_COTA_INSTALL_JOURNAL_START == 0x081F0000UL &&
                   COMPANION_U5_COTA_INSTALL_JOURNAL_START +
                           COMPANION_U5_COTA_INSTALL_JOURNAL_BYTES ==
                       COMPANION_U5_PROFILE_LEGACY_SLOT0_START,
               "U5 COTA install journal must occupy only the free Reserved prefix");
_Static_assert(COMPANION_U5_COTA_INSTALL_JOURNAL_BYTES % COMPANION_U5_OTA_FLASH_PAGE_BYTES == 0U,
               "U5 COTA install journal must be page aligned");

#endif
