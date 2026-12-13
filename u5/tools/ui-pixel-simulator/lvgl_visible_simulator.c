#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <windowsx.h>

#include "lvgl.h"
#include "lvgl_gesture_input.h"
#include "lvgl_target_view.h"
#include "lvgl_ui.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#define WIDTH 320
#define HEIGHT 240
#define SCALE 3
#define DRAW_LINES 40

static lv_color_t framebuffer[WIDTH * HEIGHT];
static lv_color_t draw_buffer[WIDTH * DRAW_LINES];
static lv_disp_drv_t display_driver;
static companion_u5_lvgl_target_view_t view;
static companion_u5_lvgl_gesture_input_t gesture;
static companion_u5_lvgl_ui_t ui;
static HWND window_handle;
static bool mouse_pressed;

static void flush_cb(lv_disp_drv_t *driver, const lv_area_t *area, lv_color_t *colors) {
    lv_coord_t y;
    lv_coord_t x;
    (void)driver;
    for (y = area->y1; y <= area->y2; y++) {
        for (x = area->x1; x <= area->x2; x++) {
            if (x >= 0 && x < WIDTH && y >= 0 && y < HEIGHT) {
                framebuffer[(size_t)y * WIDTH + (size_t)x] = *colors;
            }
            colors++;
        }
    }
    lv_disp_flush_ready(driver);
    if (window_handle != NULL) {
        InvalidateRect(window_handle, NULL, FALSE);
    }
}

static bool initialize_ui(void) {
    const companion_u5_ui_normal_state_t normal = {
        .valid = true,
        .safety_state = COMPANION_SAFETY_ACTIVE,
        .camera_privacy_state = COMPANION_PHYSICAL_RESOURCE_ENABLED,
        .microphone_privacy_state = COMPANION_PHYSICAL_RESOURCE_ENABLED,
        .environment_condition = COMPANION_ENVIRONMENT_CONDITION_NONE,
        .network_available = true,
        .s3_network_available = true,
        .esp12f_network_available = true,
        .camera_available = true,
        .microphone_available = true,
        .privacy_attention_required = false};
    const companion_u5_device_status_result_t device = {.valid = true,
                                                        .status =
                                                            COMPANION_U5_DEVICE_STATUS_NOMINAL,
                                                        .network = COMPANION_U5_NETWORK_BOTH,
                                                        .attention_required = false,
                                                        .camera_available = true,
                                                        .microphone_available = true};

    companion_u5_lvgl_ui_init(&ui);
    return companion_u5_lvgl_ui_update(&ui, &normal, &device, false);
}

static void update_view(void) {
    (void)companion_u5_lvgl_target_view_update(&view, &ui.frame);
    lv_obj_invalidate(lv_scr_act());
}

static void paint_window(HDC dc) {
    BITMAPINFO info = {0};
    uint32_t pixels[WIDTH * HEIGHT];
    size_t index;
    for (index = 0U; index < WIDTH * HEIGHT; index++) {
        pixels[index] = lv_color_to32(framebuffer[index]) | 0xff000000U;
    }
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = WIDTH;
    info.bmiHeader.biHeight = -HEIGHT;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    StretchDIBits(dc, 0, 0, WIDTH * SCALE, HEIGHT * SCALE, 0, 0, WIDTH, HEIGHT, pixels, &info,
                  DIB_RGB_COLORS, SRCCOPY);
}

static void apply_touch(bool pressed, int x, int y) {
    companion_u5_touch_state_t touch = {
        .pressed = pressed, .x = (uint16_t)(x / SCALE), .y = (uint16_t)(y / SCALE)};
    companion_u5_lvgl_touch_event_t event = COMPANION_U5_LVGL_TOUCH_NONE;
    if (companion_u5_lvgl_gesture_input_update(&gesture, &touch, ui.frame.page, &event) &&
        companion_u5_lvgl_ui_touch(&ui, event, false)) {
        update_view();
    }
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    switch (message) {
    case WM_PAINT: {
        PAINTSTRUCT paint;
        HDC dc = BeginPaint(window, &paint);
        paint_window(dc);
        EndPaint(window, &paint);
        return 0;
    }
    case WM_LBUTTONDOWN:
        mouse_pressed = true;
        SetCapture(window);
        apply_touch(true, GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam));
        return 0;
    case WM_MOUSEMOVE:
        if (mouse_pressed) {
            apply_touch(true, GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam));
        }
        return 0;
    case WM_LBUTTONUP:
        mouse_pressed = false;
        ReleaseCapture();
        apply_touch(false, GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam));
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcA(window, message, wparam, lparam);
    }
}

int main(void) {
    WNDCLASSA window_class = {0};
    RECT bounds = {0, 0, WIDTH * SCALE, HEIGHT * SCALE};
    MSG message;
    lv_disp_draw_buf_t draw;
    window_class.lpfnWndProc = window_proc;
    window_class.hInstance = GetModuleHandleA(NULL);
    window_class.lpszClassName = "CompanionLvglSimulator";
    window_class.hCursor = LoadCursor(NULL, IDC_ARROW);
    if (!RegisterClassA(&window_class)) {
        return 1;
    }
    AdjustWindowRect(&bounds, WS_OVERLAPPEDWINDOW, FALSE);
    window_handle = CreateWindowA(window_class.lpszClassName, "Companion Core LVGL Simulator",
                                  WS_OVERLAPPEDWINDOW | WS_VISIBLE, CW_USEDEFAULT, CW_USEDEFAULT,
                                  bounds.right - bounds.left, bounds.bottom - bounds.top, NULL,
                                  NULL, window_class.hInstance, NULL);
    if (window_handle == NULL) {
        return 1;
    }
    memset(framebuffer, 0, sizeof(framebuffer));
    lv_init();
    lv_disp_draw_buf_init(&draw, draw_buffer, NULL, WIDTH * DRAW_LINES);
    lv_disp_drv_init(&display_driver);
    display_driver.hor_res = WIDTH;
    display_driver.ver_res = HEIGHT;
    display_driver.flush_cb = flush_cb;
    display_driver.draw_buf = &draw;
    (void)lv_disp_drv_register(&display_driver);
    companion_u5_lvgl_gesture_input_init(&gesture);
    if (!initialize_ui() || !companion_u5_lvgl_target_view_init(&view)) {
        return 1;
    }
    update_view();
    for (;;) {
        while (PeekMessageA(&message, NULL, 0, 0, PM_REMOVE)) {
            if (message.message == WM_QUIT) {
                return 0;
            }
            TranslateMessage(&message);
            DispatchMessageA(&message);
        }
        lv_tick_inc(16U);
        (void)lv_timer_handler();
        (void)companion_u5_lvgl_target_view_animate(&view, &ui.frame, GetTickCount());
        InvalidateRect(window_handle, NULL, FALSE);
        Sleep(16U);
    }
}
