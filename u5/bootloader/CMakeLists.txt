cmake_minimum_required(VERSION 3.22)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_PROJECT_NAME companion_u5_bootloader)
if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)
    set(CMAKE_TOOLCHAIN_FILE "${CMAKE_CURRENT_LIST_DIR}/../target/cmake/gcc-arm-none-eabi.cmake"
        CACHE FILEPATH "STM32U5 ARM GNU toolchain")
endif()
project(${CMAKE_PROJECT_NAME} C ASM)

if(NOT DEFINED COMPANION_MCUBOOT_PUBLIC_KEY_C OR
   NOT EXISTS "${COMPANION_MCUBOOT_PUBLIC_KEY_C}")
    message(FATAL_ERROR "COMPANION_MCUBOOT_PUBLIC_KEY_C must name an imgtool-generated public-key C file")
endif()

set(MCUBOOT_ROOT "${CMAKE_CURRENT_LIST_DIR}/../third_party/mcuboot-2.4.0")
set(BOOTUTIL_ROOT "${MCUBOOT_ROOT}/boot/bootutil")
set(TINYCRYPT_ROOT "${MCUBOOT_ROOT}/ext/tinycrypt/lib")

add_executable(${CMAKE_PROJECT_NAME}
    src/main.c
    src/asn1_compat.c
    src/flash_map_backend.c
    src/u5_ota_rollback_counter.c
    src/u5_ota_rollback_counter_target.c
    src/u5_ota_security_counter.c
    src/u5_boot_recovery.c
    src/u5_boot_recovery_target.c
    ../app/u5_ota_transport.c
    ../app/u5_ota_staging.c
    ${COMPANION_MCUBOOT_PUBLIC_KEY_C}
    ${BOOTUTIL_ROOT}/src/bootutil_find_key.c
    ${BOOTUTIL_ROOT}/src/bootutil_img_hash.c
    ${BOOTUTIL_ROOT}/src/bootutil_img_security_cnt.c
    ${BOOTUTIL_ROOT}/src/bootutil_misc.c
    ${BOOTUTIL_ROOT}/src/bootutil_area.c
    ${BOOTUTIL_ROOT}/src/bootutil_loader.c
    ${BOOTUTIL_ROOT}/src/bootutil_public.c
    ${BOOTUTIL_ROOT}/src/caps.c
    ${BOOTUTIL_ROOT}/src/fault_injection_hardening.c
    ${BOOTUTIL_ROOT}/src/image_ecdsa.c
    ${BOOTUTIL_ROOT}/src/image_validate.c
    ${BOOTUTIL_ROOT}/src/loader.c
    ${BOOTUTIL_ROOT}/src/swap_misc.c
    ${BOOTUTIL_ROOT}/src/swap_scratch.c
    ${BOOTUTIL_ROOT}/src/tlv.c
    ${TINYCRYPT_ROOT}/source/ecc.c
    ${TINYCRYPT_ROOT}/source/ecc_dsa.c
    ${TINYCRYPT_ROOT}/source/sha256.c
    ${TINYCRYPT_ROOT}/source/utils.c
    ../target/Drivers/STM32U5xx_HAL_Driver/Src/stm32u5xx_hal.c
    ../target/Drivers/STM32U5xx_HAL_Driver/Src/stm32u5xx_hal_cortex.c
    ../target/Drivers/STM32U5xx_HAL_Driver/Src/stm32u5xx_hal_flash.c
    ../target/Drivers/STM32U5xx_HAL_Driver/Src/stm32u5xx_hal_flash_ex.c
    ../target/Drivers/STM32U5xx_HAL_Driver/Src/stm32u5xx_hal_rcc.c
    ../target/Core/Src/system_stm32u5xx.c
    ../target/startup_stm32u575xx.s)

target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE
    include
    ../app
    ${BOOTUTIL_ROOT}/include
    ${BOOTUTIL_ROOT}/src
    ${TINYCRYPT_ROOT}/include
    ../target/Core/Inc
    ../target/Drivers/STM32U5xx_HAL_Driver/Inc
    ../target/Drivers/CMSIS/Device/ST/STM32U5xx/Include
    ../target/Drivers/CMSIS/Include)
target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE STM32U575xx)
get_filename_component(COMPANION_BOOT_SOURCE_ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
target_compile_options(${CMAKE_PROJECT_NAME} PRIVATE
    -Wall -Wextra -Werror -Wno-unused-parameter
    "-ffile-prefix-map=${COMPANION_BOOT_SOURCE_ROOT}=u5"
    -ffunction-sections -fdata-sections -fstack-usage)
set_source_files_properties(${BOOTUTIL_ROOT}/src/loader.c PROPERTIES
    COMPILE_OPTIONS "-Wno-unused-but-set-variable")
target_link_options(${CMAKE_PROJECT_NAME} PRIVATE --specs=nosys.specs)

set_target_properties(${CMAKE_PROJECT_NAME} PROPERTIES
    ADDITIONAL_CLEAN_FILES "${CMAKE_PROJECT_NAME}.map")
