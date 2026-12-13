# Project-owned integration manifest for CubeMX-generated U5 sources.
#
# The .ioc file remains the sole source of pin/peripheral configuration. This
# manifest exists because CubeMX 6.18.1-RC2 emits unresolved template
# placeholders in its generated CMake project for this migrated target.

set(COMPANION_CUBEMX_ROOT "${CMAKE_CURRENT_LIST_DIR}/..")

add_library(stm32cubemx INTERFACE)
target_include_directories(stm32cubemx INTERFACE
    "${COMPANION_CUBEMX_ROOT}/Core/Inc"
    "${COMPANION_CUBEMX_ROOT}/Drivers/STM32U5xx_HAL_Driver/Inc"
    "${COMPANION_CUBEMX_ROOT}/Drivers/STM32U5xx_HAL_Driver/Inc/Legacy"
    "${COMPANION_CUBEMX_ROOT}/Drivers/CMSIS/Device/ST/STM32U5xx/Include"
    "${COMPANION_CUBEMX_ROOT}/Drivers/CMSIS/Include")
target_compile_definitions(stm32cubemx INTERFACE USE_HAL_DRIVER STM32U575xx
    $<$<CONFIG:Debug>:DEBUG>)

add_library(STM32_Drivers OBJECT)
target_sources(STM32_Drivers PRIVATE
    "${COMPANION_CUBEMX_ROOT}/Core/Src/system_stm32u5xx.c"
    "${COMPANION_CUBEMX_ROOT}/Drivers/STM32U5xx_HAL_Driver/Src/stm32u5xx_hal.c"
    "${COMPANION_CUBEMX_ROOT}/Drivers/STM32U5xx_HAL_Driver/Src/stm32u5xx_hal_adc.c"
    "${COMPANION_CUBEMX_ROOT}/Drivers/STM32U5xx_HAL_Driver/Src/stm32u5xx_hal_adc_ex.c"
    "${COMPANION_CUBEMX_ROOT}/Drivers/STM32U5xx_HAL_Driver/Src/stm32u5xx_hal_cortex.c"
    "${COMPANION_CUBEMX_ROOT}/Drivers/STM32U5xx_HAL_Driver/Src/stm32u5xx_hal_dma.c"
    "${COMPANION_CUBEMX_ROOT}/Drivers/STM32U5xx_HAL_Driver/Src/stm32u5xx_hal_dma_ex.c"
    "${COMPANION_CUBEMX_ROOT}/Drivers/STM32U5xx_HAL_Driver/Src/stm32u5xx_hal_exti.c"
    "${COMPANION_CUBEMX_ROOT}/Drivers/STM32U5xx_HAL_Driver/Src/stm32u5xx_hal_flash.c"
    "${COMPANION_CUBEMX_ROOT}/Drivers/STM32U5xx_HAL_Driver/Src/stm32u5xx_hal_flash_ex.c"
    "${COMPANION_CUBEMX_ROOT}/Drivers/STM32U5xx_HAL_Driver/Src/stm32u5xx_hal_gpio.c"
    "${COMPANION_CUBEMX_ROOT}/Drivers/STM32U5xx_HAL_Driver/Src/stm32u5xx_hal_gtzc.c"
    "${COMPANION_CUBEMX_ROOT}/Drivers/STM32U5xx_HAL_Driver/Src/stm32u5xx_hal_i2c.c"
    "${COMPANION_CUBEMX_ROOT}/Drivers/STM32U5xx_HAL_Driver/Src/stm32u5xx_hal_i2c_ex.c"
    "${COMPANION_CUBEMX_ROOT}/Drivers/STM32U5xx_HAL_Driver/Src/stm32u5xx_hal_icache.c"
    "${COMPANION_CUBEMX_ROOT}/Drivers/STM32U5xx_HAL_Driver/Src/stm32u5xx_hal_pwr.c"
    "${COMPANION_CUBEMX_ROOT}/Drivers/STM32U5xx_HAL_Driver/Src/stm32u5xx_hal_pwr_ex.c"
    "${COMPANION_CUBEMX_ROOT}/Drivers/STM32U5xx_HAL_Driver/Src/stm32u5xx_hal_rng.c"
    "${COMPANION_CUBEMX_ROOT}/Drivers/STM32U5xx_HAL_Driver/Src/stm32u5xx_hal_rcc.c"
    "${COMPANION_CUBEMX_ROOT}/Drivers/STM32U5xx_HAL_Driver/Src/stm32u5xx_hal_rcc_ex.c"
    "${COMPANION_CUBEMX_ROOT}/Drivers/STM32U5xx_HAL_Driver/Src/stm32u5xx_hal_spi.c"
    "${COMPANION_CUBEMX_ROOT}/Drivers/STM32U5xx_HAL_Driver/Src/stm32u5xx_hal_spi_ex.c"
    "${COMPANION_CUBEMX_ROOT}/Drivers/STM32U5xx_HAL_Driver/Src/stm32u5xx_hal_ospi.c"
    "${COMPANION_CUBEMX_ROOT}/Drivers/STM32U5xx_HAL_Driver/Src/stm32u5xx_ll_dlyb.c"
    "${COMPANION_CUBEMX_ROOT}/Drivers/STM32U5xx_HAL_Driver/Src/stm32u5xx_hal_uart.c"
    "${COMPANION_CUBEMX_ROOT}/Drivers/STM32U5xx_HAL_Driver/Src/stm32u5xx_hal_uart_ex.c")
target_link_libraries(STM32_Drivers PUBLIC stm32cubemx)

target_sources(${CMAKE_PROJECT_NAME} PRIVATE
    "${COMPANION_CUBEMX_ROOT}/Core/Src/main.c"
    "${COMPANION_CUBEMX_ROOT}/Core/Src/adc.c"
    "${COMPANION_CUBEMX_ROOT}/Core/Src/rng.c"
    "${COMPANION_CUBEMX_ROOT}/Core/Src/gpio.c"
    "${COMPANION_CUBEMX_ROOT}/Core/Src/gpdma.c"
    "${COMPANION_CUBEMX_ROOT}/Core/Src/linked_list.c"
    "${COMPANION_CUBEMX_ROOT}/Core/Src/i2c.c"
    "${COMPANION_CUBEMX_ROOT}/Core/Src/icache.c"
    "${COMPANION_CUBEMX_ROOT}/Core/Src/spi.c"
    "${COMPANION_CUBEMX_ROOT}/Core/Src/octospi.c"
    "${COMPANION_CUBEMX_ROOT}/Core/Src/usart.c"
    "${COMPANION_CUBEMX_ROOT}/Core/Src/stm32u5xx_hal_msp.c"
    "${COMPANION_CUBEMX_ROOT}/Core/Src/syscalls.c"
    "${COMPANION_CUBEMX_ROOT}/Core/Src/sysmem.c"
    "${COMPANION_CUBEMX_ROOT}/startup_stm32u575xx.s")

target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE STM32_Drivers
    ${TOOLCHAIN_LINK_LIBRARIES})
set_target_properties(${CMAKE_PROJECT_NAME} PROPERTIES
    ADDITIONAL_CLEAN_FILES "${CMAKE_PROJECT_NAME}.map")
