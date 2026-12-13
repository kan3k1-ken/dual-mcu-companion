cmake_minimum_required(VERSION 3.20)
project(companion_u5_ui_transition_probe C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

get_filename_component(U5_ROOT "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
get_filename_component(INTEGRATION_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
set(LV_CONF_PATH "${U5_ROOT}/target/lv_conf.h" CACHE STRING
    "Use the product LVGL configuration for the U5 UI transition probe" FORCE)
set(LV_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(LV_BUILD_DEMOS OFF CACHE BOOL "" FORCE)

add_subdirectory("${U5_ROOT}/third_party/lvgl-8.3.0" "${CMAKE_BINARY_DIR}/lvgl")
target_compile_definitions(lvgl PUBLIC LV_CONF_PATH=${LV_CONF_PATH} LV_MEM_CUSTOM=1)

add_executable(u5_ui_transition_probe
    "${U5_ROOT}/tools/u5_ui_transition_probe.c"
    "${U5_ROOT}/app/fixed_game_apps.c"
    "${U5_ROOT}/app/u5_ui_game_controller.c"
    "${U5_ROOT}/ui/lvgl_gesture_input.c"
    "${U5_ROOT}/ui/lvgl_game_view_model.c"
    "${U5_ROOT}/ui/lvgl_face_view_model.c"
    "${U5_ROOT}/ui/lvgl_ui.c"
    "${U5_ROOT}/ui/lvgl_frame_visibility.c"
    "${U5_ROOT}/ui/lvgl_render_attribution.c"
    "${U5_ROOT}/ui/lvgl_status_view.c"
    "${U5_ROOT}/third_party/lvgl-8.3.0/src/font/lv_font_simsun_16_cjk.c"
    "${U5_ROOT}/third_party/lvgl-8.3.0/src/font/lv_font_montserrat_8.c"
    "${U5_ROOT}/third_party/lvgl-8.3.0/src/font/lv_font_montserrat_12.c"
    "${U5_ROOT}/third_party/lvgl-8.3.0/src/font/lv_font_montserrat_14.c"
    "${U5_ROOT}/third_party/lvgl-8.3.0/src/font/lv_font_montserrat_16.c")
target_include_directories(u5_ui_transition_probe PRIVATE
    "${U5_ROOT}/ui"
    "${U5_ROOT}/app"
    "${U5_ROOT}/bsp"
    "${INTEGRATION_ROOT}/host"
    "${INTEGRATION_ROOT}/contracts")
target_link_libraries(u5_ui_transition_probe PRIVATE lvgl)
target_compile_definitions(u5_ui_transition_probe PRIVATE
    LV_CONF_PATH=${LV_CONF_PATH} LV_MEM_CUSTOM=1)
target_compile_options(u5_ui_transition_probe PRIVATE -Wall -Wextra -Wpedantic)
