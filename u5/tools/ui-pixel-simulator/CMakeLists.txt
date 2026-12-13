cmake_minimum_required(VERSION 3.20)
project(companion_u5_pixel_simulator C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

get_filename_component(U5_ROOT "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
get_filename_component(INTEGRATION_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
set(LV_CONF_PATH "${U5_ROOT}/target/lv_conf.h" CACHE STRING
    "Use the product LVGL configuration for the pixel simulator" FORCE)
set(LV_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(LV_BUILD_DEMOS OFF CACHE BOOL "" FORCE)

add_subdirectory("${U5_ROOT}/third_party/lvgl-8.3.0" "${CMAKE_BINARY_DIR}/lvgl")
target_compile_options(lvgl PRIVATE $<$<COMPILE_LANGUAGE:C>:-O3>)
target_compile_definitions(lvgl PUBLIC LV_CONF_PATH=${LV_CONF_PATH} LV_MEM_CUSTOM=1)

set(U5_UI_SOURCES
    "${U5_ROOT}/app/fixed_game_apps.c"
    "${U5_ROOT}/app/u5_ui_game_controller.c"
    "${U5_ROOT}/ui/lvgl_gesture_input.c"
    "${U5_ROOT}/ui/lvgl_game_view_model.c"
    "${U5_ROOT}/ui/lvgl_face_view_model.c"
    "${U5_ROOT}/ui/lvgl_ui.c"
    "${U5_ROOT}/ui/lvgl_frame_visibility.c"
    "${U5_ROOT}/ui/lvgl_html_view.c"
    "${U5_ROOT}/ui/lvgl_render_attribution.c"
    "${U5_ROOT}/ui/lvgl_sw_blend.c"
    "${U5_ROOT}/ui/lvgl_circle_cache.c"
    "${U5_ROOT}/third_party/lvgl-8.3.0/src/font/lv_font_simsun_16_cjk.c"
    "${U5_ROOT}/third_party/lvgl-8.3.0/src/font/lv_font_simsun_settings_16.c"
    "${U5_ROOT}/third_party/lvgl-8.3.0/src/font/lv_font_montserrat_12.c"
    "${U5_ROOT}/third_party/lvgl-8.3.0/src/font/lv_font_montserrat_14.c")

set_source_files_properties("${U5_ROOT}/ui/lvgl_sw_blend.c"
    PROPERTIES COMPILE_OPTIONS "-O3")

add_executable(lvgl_pixel_simulator
    "${CMAKE_CURRENT_LIST_DIR}/lvgl_pixel_simulator.c"
    ${U5_UI_SOURCES})
target_include_directories(lvgl_pixel_simulator PRIVATE
    "${U5_ROOT}/ui" "${U5_ROOT}/bsp" "${U5_ROOT}/app"
    "${INTEGRATION_ROOT}/host" "${INTEGRATION_ROOT}/contracts")
target_link_libraries(lvgl_pixel_simulator PRIVATE lvgl)
target_link_options(lvgl_pixel_simulator PRIVATE "LINKER:--wrap=_lv_draw_mask_cleanup")
target_compile_definitions(lvgl_pixel_simulator PRIVATE
    LV_CONF_PATH=${LV_CONF_PATH} LV_MEM_CUSTOM=1)
target_compile_options(lvgl_pixel_simulator PRIVATE -Wall -Wextra -Wpedantic)

add_executable(lvgl_visible_simulator WIN32
    "${CMAKE_CURRENT_LIST_DIR}/lvgl_visible_simulator.c"
    ${U5_UI_SOURCES})
target_include_directories(lvgl_visible_simulator PRIVATE
    "${U5_ROOT}/ui" "${U5_ROOT}/bsp" "${U5_ROOT}/app"
    "${INTEGRATION_ROOT}/host" "${INTEGRATION_ROOT}/contracts")
target_link_libraries(lvgl_visible_simulator PRIVATE lvgl user32 gdi32)
target_link_options(lvgl_visible_simulator PRIVATE "LINKER:--wrap=_lv_draw_mask_cleanup")
target_compile_definitions(lvgl_visible_simulator PRIVATE
    LV_CONF_PATH=${LV_CONF_PATH} LV_MEM_CUSTOM=1)
target_compile_options(lvgl_visible_simulator PRIVATE -Wall -Wextra -Wpedantic)

add_executable(test_circle_cache
    "${CMAKE_CURRENT_LIST_DIR}/test_circle_cache.c"
    "${U5_ROOT}/ui/lvgl_circle_cache.c")
target_link_libraries(test_circle_cache PRIVATE lvgl)
target_link_options(test_circle_cache PRIVATE "LINKER:--wrap=_lv_draw_mask_cleanup")
target_compile_options(test_circle_cache PRIVATE -Wall -Wextra -Wpedantic -Werror)

add_executable(test_masked_blend
    "${CMAKE_CURRENT_LIST_DIR}/test_masked_blend.c"
    "${U5_ROOT}/ui/lvgl_sw_blend.c")
target_include_directories(test_masked_blend PRIVATE "${U5_ROOT}/ui")
target_link_libraries(test_masked_blend PRIVATE lvgl)
target_compile_options(test_masked_blend PRIVATE -Wall -Wextra -Wpedantic -Werror)

foreach(BACKDROP_TOOL generate_face_backdrop test_face_backdrop)
    add_executable(${BACKDROP_TOOL} "${CMAKE_CURRENT_LIST_DIR}/test_face_backdrop.c")
    target_include_directories(${BACKDROP_TOOL} PRIVATE "${U5_ROOT}/ui")
    target_link_libraries(${BACKDROP_TOOL} PRIVATE lvgl)
    target_compile_options(${BACKDROP_TOOL} PRIVATE -Wall -Wextra -Wpedantic -Werror)
endforeach()
target_compile_definitions(generate_face_backdrop PRIVATE COMPANION_U5_FACE_BACKDROP_REFERENCE=1)
