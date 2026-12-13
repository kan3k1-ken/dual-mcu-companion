cmake_minimum_required(VERSION 3.16.0)
if(DEFINED ENV{COMPANION_S3_DEPENDENCY_SDKCONFIG})
    file(TO_CMAKE_PATH "$ENV{COMPANION_S3_DEPENDENCY_SDKCONFIG}" companion_dependency_config)
    if(NOT companion_dependency_config STREQUAL "${CMAKE_SOURCE_DIR}/.pio/config/sdkconfig.cota-release.dependencies.json"
       AND NOT companion_dependency_config STREQUAL "${CMAKE_SOURCE_DIR}/.pio/config/sdkconfig.cota-development.dependencies.json")
        message(FATAL_ERROR "Dependency config must belong to this selected S3 source root")
    endif()
    file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/config")
    configure_file("${companion_dependency_config}" "${CMAKE_BINARY_DIR}/config/sdkconfig.json" COPYONLY)
endif()
include("${CMAKE_SOURCE_DIR}/tools/cmake/esp_idf_patch.cmake")

set(COMPANION_S3_REPOSITORY "${CMAKE_CURRENT_LIST_DIR}")
include("${CMAKE_CURRENT_LIST_DIR}/tools/cmake/project_version.cmake")

# This target has no display hardware. Keep the upstream display-only modules
# out of the ESP-IDF component graph while retaining the official sources for
# display-capable board profiles. Excluding the adapter and LVGL root is
# required as ESP-IDF discovers local components even when their Kconfig
# feature is disabled.
set(EXCLUDE_COMPONENTS
    display_service
    system_ui
    espressif__esp_lv_decoder
    espressif__esp_lv_fs
    espressif__esp_lvgl_adapter
    lvgl__lvgl
    lua_module_display
    lua_module_lvgl
    lua_module_lcd
    lua_module_lcd_touch)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(s3)

set(EDGE_AGENT_FATFS_IMAGE_ROOT "${CMAKE_SOURCE_DIR}/espclaw_fs_image")
set(EDGE_AGENT_FATFS_SOURCE_ROOT "${EDGE_AGENT_FATFS_IMAGE_ROOT}/storage")
set(EDGE_AGENT_FATFS_BUILD_ROOT "${CMAKE_BINARY_DIR}/fatfs_image")
set(EDGE_AGENT_FATFS_SYSTEM_SOURCE_ROOT "${EDGE_AGENT_FATFS_IMAGE_ROOT}/system")
set(EDGE_AGENT_FATFS_SYSTEM_BUILD_ROOT "${CMAKE_BINARY_DIR}/system_fs_image")

add_custom_target(edge_agent_prepare_fatfs_image ALL
    COMMAND ${CMAKE_COMMAND} -E rm -rf "${EDGE_AGENT_FATFS_BUILD_ROOT}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${EDGE_AGENT_FATFS_BUILD_ROOT}"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${EDGE_AGENT_FATFS_SOURCE_ROOT}"
            "${EDGE_AGENT_FATFS_BUILD_ROOT}"
    VERBATIM
)

add_custom_target(edge_agent_prepare_system_fs_image ALL
    COMMAND ${CMAKE_COMMAND} -E rm -rf "${EDGE_AGENT_FATFS_SYSTEM_BUILD_ROOT}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${EDGE_AGENT_FATFS_SYSTEM_BUILD_ROOT}"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${EDGE_AGENT_FATFS_SYSTEM_SOURCE_ROOT}"
            "${EDGE_AGENT_FATFS_SYSTEM_BUILD_ROOT}"
    VERBATIM
)

fatfs_create_rawflash_image(system "${EDGE_AGENT_FATFS_SYSTEM_BUILD_ROOT}" FLASH_IN_PROJECT)
fatfs_create_spiflash_image(storage "${EDGE_AGENT_FATFS_BUILD_ROOT}" FLASH_IN_PROJECT)

skill_builder_configure_skill_sync(
    TARGET fatfs_system_bin
    SKILL_OUTPUT_DIR "${EDGE_AGENT_FATFS_SYSTEM_BUILD_ROOT}/skills"
)

lua_module_builder_configure_builtin_lua_sync(
    TARGET fatfs_system_bin
    BUILTIN_OUTPUT_DIR "${EDGE_AGENT_FATFS_SYSTEM_BUILD_ROOT}/scripts/builtin"
    DOCS_OUTPUT_DIR "${EDGE_AGENT_FATFS_SYSTEM_BUILD_ROOT}/scripts/docs"
)

add_dependencies(skill_builder_sync_skills edge_agent_prepare_system_fs_image)
add_dependencies(lua_module_builder_sync_builtin_scripts edge_agent_prepare_system_fs_image)
add_dependencies(lua_module_builder_sync_docs edge_agent_prepare_system_fs_image)
add_dependencies(fatfs_system_bin edge_agent_prepare_system_fs_image)
add_dependencies(fatfs_storage_bin edge_agent_prepare_fatfs_image)
