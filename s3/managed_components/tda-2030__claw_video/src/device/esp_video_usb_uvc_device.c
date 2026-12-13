/*
 * SPDX-FileCopyrightText: 2025-2026 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: ESPRESSIF MIT
 */

// #undef LOG_LOCAL_LEVEL
// #define LOG_LOCAL_LEVEL ESP_LOG_DEBUG

#include <string.h>
#include "esp_log.h"
#include "esp_heap_caps.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"

#include "usb/usb_host.h"
#include "usb/uvc_host.h"
#include "esp_private/uvc_esp_video.h"

#include "esp_video.h"
#include "esp_video_device.h"
#include "esp_video_device_internal.h"
#include "esp_video_ioctl.h"

#define UVC_NAME_PREFIX    "USB-UVC"

#if CONFIG_SPIRAM
#define FRAME_MEM_CAPS                  MALLOC_CAP_SPIRAM
#else
#define FRAME_MEM_CAPS                  MALLOC_CAP_DEFAULT
#endif

#define UVC_DEVICE_INIT_TASK_STACK_SIZE (3 * 1024)
#define UVC_DEVICE_INIT_TASK_PRIORITY   5

#define UVC_DEVICE_URB_SIZE             CONFIG_USB_UVC_VIDEO_DEVICE_URB_SIZE
#define UVC_MONITOR_FRAME_BUFFERS        1
#define UVC_MONITOR_URBS                 1

#define UVC_INIT_TIMEOUT_MS             CONFIG_USB_UVC_INIT_TIMEOUT_MS
#define UVC_INIT_MAX_PHYSICAL_DEVICES   6
#define UVC_INIT_MAX_STREAMS_PER_DEVICE 6

#define UVC_INTERVAL_DENOMINATOR        (10 * 1000 * 1000)

struct uvc_video {
    uvc_host_stream_hdl_t stream_hdl;
    uvc_host_stream_hdl_t monitor_hdl;
    struct esp_video *video;
    struct uvc_video_core *core;

    uint8_t dev_addr;
    uint8_t stream_index;
    uint32_t frame_info_num;
    uvc_host_frame_info_t *frame_info;
    uint8_t *frame_info_fmt_index;
    uvc_host_frame_info_t *frame_info_cache;
    size_t frame_info_cache_num;
    volatile bool online;
    volatile bool disconnecting;
    uint32_t generation;
    uint32_t opened_generation;
    uvc_host_stream_hdl_t disconnect_hdl;

    /* Current Configuration */
    enum uvc_host_stream_format uvc_stream_format;
    uint32_t interval;

    SemaphoreHandle_t ready_sem;
    SemaphoreHandle_t mutex;
};

struct uvc_video_core {
    portMUX_TYPE lock;

    uint8_t uvc_video_num;
    struct uvc_video uvc_video[0];
};

struct uvc_device_init_task_args {
    uvc_host_driver_event_data_t event;
    struct uvc_video_core *core;
};

static const char *TAG = "usb_uvc_device";
static struct uvc_video_core *s_uvc_video_core = NULL;

static bool uvc_video_is_online(const struct uvc_video *device)
{
    return device && device->online;
}

static bool uvc_video_is_current_session(const struct uvc_video *device)
{
    return uvc_video_is_online(device) && !device->disconnecting && device->dev_addr && device->opened_generation == device->generation;
}

static esp_err_t uvc_video_open_monitor(struct uvc_video *device);
static void uvc_video_close_monitor(struct uvc_video *device);
static void uvc_video_monitor_task(void *arg);
static void uvc_video_disconnect_task(void *arg);

static uvc_host_frame_t *uvc_video_take_frame(struct esp_video *video, struct esp_video_buffer_element *element)
{
    uvc_host_frame_t *frame;

    portENTER_CRITICAL_SAFE(&video->stream_lock);
    frame = (uvc_host_frame_t *)element->priv_data;
    element->priv_data = NULL;
    portEXIT_CRITICAL_SAFE(&video->stream_lock);
    return frame;
}

static void uvc_video_return_frames(struct esp_video *video, uvc_host_stream_hdl_t stream_hdl)
{
    struct esp_video_buffer *buffer = CAPTURE_VIDEO_BUF(video);

    if (!buffer || !stream_hdl) {
        return;
    }

    for (int i = 0; i < buffer->info.count; i++) {
        uvc_host_frame_t *frame = uvc_video_take_frame(video, &buffer->element[i]);
        if (frame) {
            esp_err_t ret = uvc_host_frame_return(stream_hdl, frame);
            if (ret != ESP_OK) {
                ESP_LOGW(TAG, "Failed to return disconnected UVC frame: %s", esp_err_to_name(ret));
            }
        }
    }
}

static bool uvc_video_disconnect(struct uvc_video *device, uvc_host_stream_hdl_t stream_hdl)
{
    struct uvc_video_core *core = device->core;
    struct esp_video *video = device->video;
    uint8_t dev_addr = 0;
    uint8_t stream_index = 0;
    bool schedule_cleanup = false;

    portENTER_CRITICAL(&core->lock);
    if (device->disconnecting || (stream_hdl != device->stream_hdl && stream_hdl != device->monitor_hdl)) {
        portEXIT_CRITICAL(&core->lock);
        return false;
    }
    dev_addr = device->dev_addr;
    stream_index = device->stream_index;
    device->online = false;
    device->disconnecting = true;
    device->generation++;
    device->disconnect_hdl = stream_hdl;
    schedule_cleanup = true;
    portEXIT_CRITICAL(&core->lock);

    ESP_LOGW(TAG, "UVC device disconnected, addr=%u stream=%u", dev_addr, stream_index);
    esp_video_mark_removed(video);
    if (schedule_cleanup && xTaskCreate(uvc_video_disconnect_task, "uvc_disconnect", UVC_DEVICE_INIT_TASK_STACK_SIZE,
                                        device, UVC_DEVICE_INIT_TASK_PRIORITY, NULL) != pdPASS) {
        ESP_LOGE(TAG, "Failed to create UVC disconnect cleanup task");
    }
    xSemaphoreTake(device->ready_sem, 0);
    return true;
}

static uint32_t uvc_to_v4l2_format(enum uvc_host_stream_format uvc_format, uint8_t *bpp_ptr)
{
    uint32_t bpp = 0;
    uint32_t v4l2_format = 0;

    switch (uvc_format) {
    case UVC_VS_FORMAT_YUY2:
        bpp = 2;
        v4l2_format = V4L2_PIX_FMT_YUYV;
        break;
    case UVC_VS_FORMAT_MJPEG:
        bpp = 1;
        v4l2_format = V4L2_PIX_FMT_JPEG;
        break;
    case UVC_VS_FORMAT_H264:
        bpp = 1;
        v4l2_format = V4L2_PIX_FMT_H264;
        break;
    case UVC_VS_FORMAT_H265:
        bpp = 1;
        v4l2_format = V4L2_PIX_FMT_HEVC;
        break;
    default:
        ESP_LOGE(TAG, "Unsupported pixel format %d", uvc_format);
        return 0; // Invalid format
    }

    if (bpp_ptr) {
        *bpp_ptr = bpp;
    }

    return v4l2_format;
}

static esp_err_t v4l2_to_uvc_format(uint32_t v4l2_format, enum uvc_host_stream_format *uvc_format)
{
    switch (v4l2_format) {
    case V4L2_PIX_FMT_YUYV:
        *uvc_format = UVC_VS_FORMAT_YUY2;
        return ESP_OK;
    case V4L2_PIX_FMT_JPEG:
        *uvc_format = UVC_VS_FORMAT_MJPEG;
        return ESP_OK;
    case V4L2_PIX_FMT_H264:
        *uvc_format = UVC_VS_FORMAT_H264;
        return ESP_OK;
    case V4L2_PIX_FMT_HEVC:
        *uvc_format = UVC_VS_FORMAT_H265;
        return ESP_OK;
    default:
        ESP_LOGE(TAG, "Unsupported pixel format %" PRIu32, v4l2_format);
        return ESP_ERR_INVALID_ARG;
    }
}

static bool uvc_frame_callback(const uvc_host_frame_t *frame, void *user_ctx)
{
    struct esp_video *video = (struct esp_video *)user_ctx;
    struct uvc_video *device = VIDEO_PRIV_DATA(struct uvc_video *, video);

    if (!uvc_video_is_current_session(device) || esp_video_is_removed(video)) {
        return true;
    }
    struct esp_video_buffer *buffer = CAPTURE_VIDEO_BUF(video);
    struct esp_video_buffer_element *element = esp_video_buffer_get_element_by_buffer(buffer, frame->data);

    if (!element) {
        ESP_LOGW(TAG, "UVC frame buffer is not registered");
        return true;
    }

    portENTER_CRITICAL_SAFE(&video->stream_lock);
    element->priv_data = (void *)frame;
    portEXIT_CRITICAL_SAFE(&video->stream_lock);

    esp_err_t ret = CAPTURE_VIDEO_DONE_BUF(video, frame->data, frame->data_len);
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "Failed to submit UVC frame: %s", esp_err_to_name(ret));
        uvc_video_take_frame(video, element);
        return true;
    }

    return false;
}

static void uvc_event_callback(const uvc_host_stream_event_data_t *event, void *user_ctx)
{
    switch (event->type) {
    case UVC_HOST_TRANSFER_ERROR:
        ESP_LOGD(TAG, "USB error has occurred, err_no = %i", event->transfer_error.error);
        break;
    case UVC_HOST_DEVICE_DISCONNECTED: {
        struct esp_video *video = (struct esp_video *)user_ctx;
        struct uvc_video *device = VIDEO_PRIV_DATA(struct uvc_video *, video);

        if (!uvc_video_disconnect(device, event->device_disconnected.stream_hdl)) {
            ESP_LOGD(TAG, "Ignored stale UVC disconnect event");
        }
        break;
    }
    case UVC_HOST_FRAME_BUFFER_OVERFLOW:
        ESP_LOGD(TAG, "Frame buffer overflow");
        break;
    case UVC_HOST_FRAME_BUFFER_UNDERFLOW:
        ESP_LOGD(TAG, "Frame buffer underflow");
        break;
    default:
        abort();
        break;
    }
}

static void uvc_host_driver_event_callback(const uvc_host_driver_event_data_t *event, void *user_ctx)
{
    struct uvc_video_core *core = (struct uvc_video_core *)user_ctx;

    switch (event->type) {
    case UVC_HOST_DRIVER_EVENT_DEVICE_CONNECTED: {
        struct uvc_video *found_device = NULL;

        ESP_LOGD(TAG, "Device connected");

        /**
         * Active the video device with given stream parameters
         */

        portENTER_CRITICAL(&core->lock);
        for (int i = 0; i < core->uvc_video_num; i++) {
            struct uvc_video *device = &core->uvc_video[i];

            if (device->dev_addr == 0) {
                device->dev_addr = event->device_connected.dev_addr;
                device->stream_index = event->device_connected.uvc_stream_index;
                device->frame_info_num = event->device_connected.frame_info_num;
                device->online = true;
                device->generation++;
                found_device = device;
                break;
            }
        }
        portEXIT_CRITICAL(&core->lock);

        if (!found_device) {
            ESP_LOGD(TAG, "No free UVC device found");
            break;
        }

        ESP_LOGD(TAG, "UVC device found, dev_addr = %d, stream_index = %d",
                 found_device->dev_addr, found_device->stream_index);
        struct uvc_device_init_task_args *args = malloc(sizeof(*args));
        if (!args) {
            ESP_LOGE(TAG, "Failed to allocate UVC monitor task arguments");
            break;
        }
        args->event = *event;
        args->core = core;
        if (xTaskCreate(uvc_video_monitor_task, "uvc_monitor", UVC_DEVICE_INIT_TASK_STACK_SIZE, args,
                        UVC_DEVICE_INIT_TASK_PRIORITY, NULL) != pdPASS) {
            ESP_LOGE(TAG, "Failed to create UVC monitor task");
            free(args);
        }
        break;
    }
    default:
        ESP_LOGD(TAG, "Unknown UVC host driver event type: %d", event->type);
        break;
    }
}

static esp_err_t uvc_video_open_monitor(struct uvc_video *device)
{
    esp_err_t ret;
    size_t frame_info_num;
    uvc_host_frame_info_t *frame_info = NULL;
    uvc_host_stream_hdl_t monitor_hdl = NULL;
    uint8_t dev_addr;
    uint8_t stream_index;
    uint32_t generation;

    portENTER_CRITICAL(&device->core->lock);
    dev_addr = device->dev_addr;
    stream_index = device->stream_index;
    generation = device->generation;
    if (!device->online || !dev_addr || device->monitor_hdl || device->stream_hdl) {
        portEXIT_CRITICAL(&device->core->lock);
        return ESP_ERR_INVALID_STATE;
    }
    frame_info_num = device->frame_info_num;
    portEXIT_CRITICAL(&device->core->lock);

    frame_info = calloc(frame_info_num, sizeof(*frame_info));
    ESP_RETURN_ON_FALSE(frame_info, ESP_ERR_NO_MEM, TAG, "Failed to allocate UVC monitor frame info");
    ret = uvc_host_get_frame_list(dev_addr, stream_index, (uvc_host_frame_info_t (*)[1])frame_info, &frame_info_num);
    if (ret != ESP_OK || !frame_info_num) {
        ESP_LOGW(TAG, "Failed to get UVC monitor frame info: %s", esp_err_to_name(ret));
        free(frame_info);
        return ret == ESP_OK ? ESP_ERR_NOT_FOUND : ret;
    }

    int selected = 0;
    uint32_t selected_area = UINT32_MAX;
    for (size_t i = 0; i < frame_info_num; i++) {
        uint32_t area = frame_info[i].h_res * frame_info[i].v_res;
        if (uvc_to_v4l2_format(frame_info[i].format, NULL) && area < selected_area) {
            selected = i;
            selected_area = area;
        }
    }

    const uvc_host_stream_config_t monitor_config = {
        .event_cb = uvc_event_callback,
        .frame_cb = NULL,
        .user_ctx = device->video,
        .usb = {
            .dev_addr = dev_addr,
            .vid = UVC_HOST_ANY_VID,
            .pid = UVC_HOST_ANY_PID,
            .uvc_stream_index = stream_index,
        },
        .vs_format = {
            .h_res = frame_info[selected].h_res,
            .v_res = frame_info[selected].v_res,
            .fps = (float)UVC_INTERVAL_DENOMINATOR / (float)frame_info[selected].default_interval,
            .format = frame_info[selected].format,
        },
        .advanced = {
            .number_of_frame_buffers = UVC_MONITOR_FRAME_BUFFERS,
            .number_of_urbs = UVC_MONITOR_URBS,
        },
    };

    ret = uvc_host_stream_open(&monitor_config, 0, &monitor_hdl);
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "Failed to open UVC monitor: %s", esp_err_to_name(ret));
        free(frame_info);
        return ret;
    }

    bool current;
    uvc_host_frame_info_t *old_frame_info_cache = NULL;
    portENTER_CRITICAL(&device->core->lock);
    current = device->online && device->dev_addr == dev_addr && device->stream_index == stream_index && device->generation == generation;
    if (current) {
        device->monitor_hdl = monitor_hdl;
        old_frame_info_cache = device->frame_info_cache;
        device->frame_info_cache = frame_info;
        device->frame_info_cache_num = frame_info_num;
    }
    portEXIT_CRITICAL(&device->core->lock);
    if (!current) {
        uvc_host_stream_close(monitor_hdl);
        free(frame_info);
        return ESP_ERR_NOT_FOUND;
    }
    free(old_frame_info_cache);

    esp_video_mark_present(device->video);
    xSemaphoreGive(device->ready_sem);
    ESP_LOGI(TAG, "UVC monitor opened, addr=%u stream=%u", dev_addr, stream_index);
    return ESP_OK;
}

static void uvc_video_close_monitor(struct uvc_video *device)
{
    uvc_host_stream_hdl_t monitor_hdl;

    portENTER_CRITICAL(&device->core->lock);
    monitor_hdl = device->monitor_hdl;
    device->monitor_hdl = NULL;
    portEXIT_CRITICAL(&device->core->lock);
    if (monitor_hdl) {
        esp_err_t ret = uvc_host_stream_close(monitor_hdl);
        if (ret != ESP_OK) {
            ESP_LOGW(TAG, "Failed to close UVC monitor: %s", esp_err_to_name(ret));
        }
    }
}

static void uvc_video_monitor_task(void *arg)
{
    struct uvc_device_init_task_args *args = arg;
    struct uvc_video *device = NULL;

    portENTER_CRITICAL(&args->core->lock);
    for (int i = 0; i < args->core->uvc_video_num; i++) {
        struct uvc_video *candidate = &args->core->uvc_video[i];
        if (candidate->online && candidate->dev_addr == args->event.device_connected.dev_addr &&
                candidate->stream_index == args->event.device_connected.uvc_stream_index) {
            device = candidate;
            break;
        }
    }
    portEXIT_CRITICAL(&args->core->lock);

    if (device && xSemaphoreTake(device->mutex, portMAX_DELAY) == pdPASS) {
        uvc_video_open_monitor(device);
        xSemaphoreGive(device->mutex);
    }
    free(args);
    vTaskDelete(NULL);
}

static void uvc_video_disconnect_task(void *arg)
{
    struct uvc_video *device = arg;
    uvc_host_stream_hdl_t stream_hdl;
    esp_err_t ret = ESP_FAIL;

    xSemaphoreTake(device->mutex, portMAX_DELAY);
    portENTER_CRITICAL(&device->core->lock);
    stream_hdl = device->disconnect_hdl;
    portEXIT_CRITICAL(&device->core->lock);

    if (stream_hdl) {
        uvc_video_return_frames(device->video, stream_hdl);
        for (int attempt = 0; attempt < 3; attempt++) {
            ret = uvc_host_stream_close(stream_hdl);
            if (ret == ESP_OK) {
                break;
            }
            vTaskDelay(pdMS_TO_TICKS(10));
        }
    }

    portENTER_CRITICAL(&device->core->lock);
    if (ret == ESP_OK && device->disconnect_hdl == stream_hdl) {
        device->stream_hdl = NULL;
        device->monitor_hdl = NULL;
        device->disconnect_hdl = NULL;
        device->dev_addr = 0;
        device->stream_index = 0;
        device->frame_info_num = 0;
        device->disconnecting = false;
    }
    portEXIT_CRITICAL(&device->core->lock);
    xSemaphoreGive(device->mutex);

    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to close disconnected UVC stream: %s", esp_err_to_name(ret));
    }
    vTaskDelete(NULL);
}

static void uvc_video_open_existing_monitors(struct uvc_video_core *core)
{
    uint8_t dev_addr_list[UVC_INIT_MAX_PHYSICAL_DEVICES] = {0};
    int num_of_devices = 0;

    usb_host_device_addr_list_fill(sizeof(dev_addr_list), dev_addr_list, &num_of_devices);
    for (int i = 0; i < num_of_devices; i++) {
        for (int stream_index = 0; stream_index < UVC_INIT_MAX_STREAMS_PER_DEVICE; stream_index++) {
            size_t frame_info_num = 0;
            if (uvc_host_get_frame_list(dev_addr_list[i], stream_index, NULL, &frame_info_num) != ESP_OK || !frame_info_num) {
                continue;
            }

            struct uvc_video *device = NULL;
            portENTER_CRITICAL(&core->lock);
            for (int j = 0; j < core->uvc_video_num; j++) {
                if (!core->uvc_video[j].dev_addr) {
                    device = &core->uvc_video[j];
                    device->dev_addr = dev_addr_list[i];
                    device->stream_index = stream_index;
                    device->frame_info_num = frame_info_num;
                    device->online = true;
                    device->generation++;
                    break;
                }
            }
            portEXIT_CRITICAL(&core->lock);

            if (device && xSemaphoreTake(device->mutex, portMAX_DELAY) == pdPASS) {
                uvc_video_open_monitor(device);
                xSemaphoreGive(device->mutex);
            }
            break;
        }
    }
}

static esp_err_t uvc_video_init(struct esp_video *video)
{
    esp_err_t ret = ESP_OK;
    struct uvc_video *device = VIDEO_PRIV_DATA(struct uvc_video *, video);

    xSemaphoreTake(device->mutex, portMAX_DELAY);
    if (!uvc_video_is_online(device) || !device->monitor_hdl) {
        ESP_LOGI(TAG, "Waiting for UVC monitor...");
        if (xSemaphoreTake(device->ready_sem, UVC_INIT_TIMEOUT_MS / portTICK_PERIOD_MS) != pdPASS) {
            ESP_LOGE(TAG, "Failed to take UVC device ready semaphore");
            xSemaphoreGive(device->mutex);
            return ESP_ERR_NOT_FOUND;
        }
    }

    ESP_GOTO_ON_FALSE(uvc_video_is_online(device) && device->dev_addr, ESP_ERR_NOT_FOUND, fail0, TAG, "UVC device=%p is not connected", device);
    ESP_GOTO_ON_FALSE(device->frame_info_cache && device->frame_info_cache_num, ESP_ERR_NOT_FOUND, fail0, TAG, "UVC device=%p has no frame info cache", device);

    device->frame_info_num = device->frame_info_cache_num;
    device->frame_info = malloc((sizeof(uvc_host_frame_info_t) + sizeof(uint8_t)) * device->frame_info_num);
    ESP_GOTO_ON_FALSE(device->frame_info, ESP_ERR_NO_MEM, fail0, TAG, "Failed to allocate memory for frame info");

    device->frame_info_fmt_index = (uint8_t *)device->frame_info + sizeof(uvc_host_frame_info_t) * device->frame_info_num;
    memset(device->frame_info_fmt_index, -1, sizeof(uint8_t) * device->frame_info_num);

    memcpy(device->frame_info, device->frame_info_cache, sizeof(*device->frame_info) * device->frame_info_num);

#if 0
    for (int i = 0; i < device->frame_info_num; i++) {
        ESP_LOGI(TAG, "Frame info %d: format=%d, h_res=%d, v_res=%d, default_interval=%d, interval_type=%d", i,
                 device->frame_info[i].format, device->frame_info[i].h_res, device->frame_info[i].v_res, device->frame_info[i].default_interval,
                 device->frame_info[i].interval_type);
        if (device->frame_info[i].interval_type == 0) {
            ESP_LOGI(TAG, "\tinterval_min = %d, interval_max = %d, interval_step = %d",
                     device->frame_info[i].interval_min, device->frame_info[i].interval_max, device->frame_info[i].interval_step);
        } else {
            int num = MIN(device->frame_info[i].interval_type, CONFIG_UVC_INTERVAL_ARRAY_SIZE);
            for (int j = 0; j < num; j++) {
                ESP_LOGI(TAG, "\tinterval[%d] = %d", j, device->frame_info[i].interval[j]);
            }
        }
    }
#endif

    /*
     * Build a mapping table from UVC format index to V4L2 format index
     */
    int min_uvc_fmt_index = UVC_VS_FORMAT_MJPEG;
    int max_uvc_fmt_index = UVC_VS_FORMAT_H265;
    int v4l2_fmt_index = 0;
    for (int index = min_uvc_fmt_index; index <= max_uvc_fmt_index; index++) {
        int j;
        bool found = false;

        for (j = 0; j < device->frame_info_num; j++) {
            if (device->frame_info[j].format == index) {
                found = true;
                break;
            }
        }

        if (found) {
            for (; j < device->frame_info_num; j++) {
                if (device->frame_info[j].format == index) {
                    device->frame_info_fmt_index[j] = v4l2_fmt_index;
                }
            }
        }

        v4l2_fmt_index++;
    }

    uint8_t bpp = 0;
    uvc_host_frame_info_t *frame_info = &device->frame_info[0];

    struct v4l2_format format = {
        .type = V4L2_BUF_TYPE_VIDEO_CAPTURE,
        .fmt.pix = {
            .width = frame_info->h_res,
            .height = frame_info->v_res,
            .pixelformat = uvc_to_v4l2_format(frame_info->format, &bpp),
        },
    };
    ESP_GOTO_ON_ERROR(esp_video_config_buffer(video, &format, FRAME_MEM_CAPS), fail1, TAG, "failed to configure stream buffer");

    device->uvc_stream_format = frame_info->format;
    device->interval = frame_info->default_interval;
    device->opened_generation = device->generation;
    xSemaphoreGive(device->mutex);
    return ESP_OK;

fail1:
    free(device->frame_info);
    device->frame_info = NULL;
fail0:
    xSemaphoreGive(device->ready_sem);
    xSemaphoreGive(device->mutex);
    return ret;
}

static esp_err_t uvc_video_start(struct esp_video *video, uint32_t type)
{
    esp_err_t ret = ESP_OK;
    struct esp_video_buffer *buffer = CAPTURE_VIDEO_BUF(video);
    struct esp_video_buffer_info *info = &buffer->info;
    int buffer_count = info->count;
    uint8_t *buffer_array[buffer_count];
    struct uvc_video *device = VIDEO_PRIV_DATA(struct uvc_video *, video);

    xSemaphoreTake(device->mutex, portMAX_DELAY);
    if (!uvc_video_is_current_session(device)) {
        ESP_LOGW(TAG, "UVC device=%p is not connected", device);
        xSemaphoreGive(device->mutex);
        return ESP_ERR_NOT_FOUND;
    }

    uvc_video_close_monitor(device);
    if (!uvc_video_is_current_session(device)) {
        ret = ESP_ERR_NOT_FOUND;
        goto fail0;
    }

    for (int i = 0; i < buffer_count; i++) {
        buffer->element[i].priv_data = NULL;
        buffer_array[i] = buffer->element[i].buffer;
    }

    uvc_host_stream_config_t stream_config = {
        .event_cb = uvc_event_callback,
        .frame_cb = uvc_frame_callback,
        .user_ctx = video,
        .usb = {
            .dev_addr = device->dev_addr,
            .vid = UVC_HOST_ANY_VID,
            .pid = UVC_HOST_ANY_PID,
            .uvc_stream_index = device->stream_index,
        },
        .vs_format = {
            .h_res = device->frame_info[0].h_res,
            .v_res = device->frame_info[0].v_res,
            .fps = (float)UVC_INTERVAL_DENOMINATOR / (float)device->frame_info[0].default_interval,
            .format = device->frame_info[0].format,
        },
        .advanced = {
            .number_of_frame_buffers = info->count,
            .frame_size = info->size,
            .frame_heap_caps = info->caps,
            .number_of_urbs = buffer_count,
            .user_frame_buffers = buffer_array,
            .urb_size = UVC_DEVICE_URB_SIZE,
        },
    };

    device->stream_hdl = NULL;
    ESP_GOTO_ON_ERROR(uvc_host_stream_open(&stream_config, 0, &device->stream_hdl), fail0, TAG, "Failed to open UVC stream");

    uvc_host_stream_format_t uvc_format = {
        .h_res = CAPTURE_VIDEO_GET_FORMAT_WIDTH(video),
        .v_res = CAPTURE_VIDEO_GET_FORMAT_HEIGHT(video),
        .fps = (float)UVC_INTERVAL_DENOMINATOR / (float)device->interval,
        .format = device->uvc_stream_format,
    };
    ESP_GOTO_ON_ERROR(uvc_host_stream_format_select(device->stream_hdl, &uvc_format), fail1, TAG, "Failed to set UVC format");
    ESP_GOTO_ON_ERROR(uvc_host_stream_start(device->stream_hdl), fail1, TAG, "Failed to start UVC stream");

    xSemaphoreGive(device->mutex);
    return ESP_OK;

fail1:
    uvc_host_stream_close(device->stream_hdl);
    device->stream_hdl = NULL;
fail0:
    if (uvc_video_is_online(device) && !device->monitor_hdl) {
        uvc_video_open_monitor(device);
    }
    xSemaphoreGive(device->mutex);
    return ret;
}

static esp_err_t uvc_video_stop(struct esp_video *video, uint32_t type)
{
    struct uvc_video *device = VIDEO_PRIV_DATA(struct uvc_video *, video);
    struct esp_video_buffer *buffer = CAPTURE_VIDEO_BUF(video);
    int buffer_count = CAPTURE_VIDEO_BUF_COUNT(video);

    xSemaphoreTake(device->mutex, portMAX_DELAY);
    if (!device->stream_hdl) {
        xSemaphoreGive(device->mutex);
        return ESP_OK;
    }

    if (uvc_video_is_online(device)) {
        esp_err_t ret = uvc_host_stream_stop(device->stream_hdl);
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "Failed to stop UVC stream: %s", esp_err_to_name(ret));
            xSemaphoreGive(device->mutex);
            return ret;
        }
    }

    /**
     * Free all cached frames to avoid UVC stream stop failed
     */
    uvc_video_return_frames(video, device->stream_hdl);

    if (uvc_video_is_online(device)) {
        esp_err_t ret = uvc_host_stream_close(device->stream_hdl);
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "Failed to close UVC stream: %s", esp_err_to_name(ret));
            xSemaphoreGive(device->mutex);
            return ret;
        }
    }
    device->stream_hdl = NULL;

    /**
     * Clear the private data of the buffer elements, so will not be passed to the UVC stream in the function uvc_video_notify.
     */
    for (int i = 0; i < buffer_count; i++) {
        buffer->element[i].priv_data = NULL;
    }

    if (uvc_video_is_online(device)) {
        esp_err_t ret = uvc_video_open_monitor(device);
        if (ret != ESP_OK) {
            ESP_LOGW(TAG, "Failed to restore UVC monitor: %s", esp_err_to_name(ret));
        }
    }
    xSemaphoreGive(device->mutex);
    return ESP_OK;
}

static esp_err_t uvc_video_deinit(struct esp_video *video)
{
    struct uvc_video *device = VIDEO_PRIV_DATA(struct uvc_video *, video);

    free(device->frame_info);
    device->frame_info = NULL;

    xSemaphoreGive(device->ready_sem);
    if (uvc_video_is_online(device)) {
        esp_video_mark_present(video);
    }

    return ESP_OK;
}

static esp_err_t uvc_video_enum_format(struct esp_video *video, uint32_t type, uint32_t index, uint32_t *pixel_format)
{
    esp_err_t ret = ESP_ERR_INVALID_ARG;
    struct uvc_video *device = VIDEO_PRIV_DATA(struct uvc_video *, video);

    ESP_RETURN_ON_FALSE(device->dev_addr, ESP_ERR_NOT_FOUND, TAG, "UVC device=%p is not connected", device);

    if (index >= device->frame_info_num) {
        ESP_LOGD(TAG, "Index %"PRIu32" is out of range", index);
        return ESP_ERR_INVALID_ARG;
    }

    for (int i = 0; i < device->frame_info_num; i++) {
        if (device->frame_info_fmt_index[i] == index) {
            *pixel_format = uvc_to_v4l2_format(device->frame_info[i].format, NULL);
            ret = ESP_OK;
            break;
        }
    }

    return ret;
}

static esp_err_t uvc_video_set_format(struct esp_video *video, const struct v4l2_format *format)
{
    enum uvc_host_stream_format uvc_stream_format;
    struct uvc_video *device = VIDEO_PRIV_DATA(struct uvc_video *, video);

    ESP_RETURN_ON_FALSE(device->dev_addr, ESP_ERR_NOT_FOUND, TAG, "UVC device=%p is not connected", device);

    ESP_RETURN_ON_ERROR(v4l2_to_uvc_format(GET_FORMAT_PIXEL_FORMAT(format), &uvc_stream_format), TAG, "Failed to convert V4L2 format to UVC format");

    uint32_t width = GET_FORMAT_WIDTH(format);
    uint32_t height = GET_FORMAT_HEIGHT(format);
    uint32_t interval = 0;
    bool found = false;
    for (int i = 0; i < device->frame_info_num; i++) {
        if (device->frame_info[i].format == uvc_stream_format) {
            if (device->frame_info[i].h_res == width && device->frame_info[i].v_res == height) {
                interval = device->frame_info[i].default_interval;
                found = true;
                break;
            }
        }
    }

    if (!found) {
        return ESP_ERR_INVALID_ARG;
    }

    ESP_RETURN_ON_ERROR(esp_video_config_buffer(video, format, FRAME_MEM_CAPS), TAG, "failed to configure stream buffer");

    device->uvc_stream_format = uvc_stream_format;
    device->interval = interval;

    return ESP_OK;
}

static esp_err_t uvc_video_notify(struct esp_video *video, enum esp_video_event event, void *arg)
{
    struct uvc_video *device = VIDEO_PRIV_DATA(struct uvc_video *, video);

    if (event != ESP_VIDEO_BUFFER_VALID) {
        return ESP_OK;
    }

    xSemaphoreTake(device->mutex, portMAX_DELAY);
    struct esp_video_buffer_element *element = CAPTURE_VIDEO_GET_QUEUED_ELEMENT(video);
    uvc_host_frame_t *frame = element ? uvc_video_take_frame(video, element) : NULL;
    uvc_host_stream_hdl_t stream_hdl = device->stream_hdl;
    esp_err_t ret = ESP_OK;
    if (frame && stream_hdl) {
        ret = uvc_host_frame_return(stream_hdl, frame);
        if (ret != ESP_OK) {
            ESP_LOGW(TAG, "Failed to return UVC frame: %s", esp_err_to_name(ret));
        }
    }
    xSemaphoreGive(device->mutex);

    return ret;
}

static esp_err_t uvc_video_set_parm(struct esp_video *video, struct v4l2_streamparm *stream_parm, struct esp_video_stream *stream)
{
    struct uvc_video *device = VIDEO_PRIV_DATA(struct uvc_video *, video);
    struct v4l2_fract *time_per_frame = &stream_parm->parm.capture.timeperframe;

    ESP_RETURN_ON_FALSE(time_per_frame->numerator > 0 && time_per_frame->denominator > 0, ESP_ERR_INVALID_ARG, TAG, "Invalid time per frame");
    ESP_RETURN_ON_FALSE(device->dev_addr, ESP_ERR_NOT_FOUND, TAG, "UVC device=%p is not connected", device);

    bool found = false;
    uint32_t width = CAPTURE_VIDEO_GET_FORMAT_WIDTH(video);
    uint32_t height = CAPTURE_VIDEO_GET_FORMAT_HEIGHT(video);
    uint32_t interval = (float)UVC_INTERVAL_DENOMINATOR / (float)time_per_frame->denominator * time_per_frame->numerator;

    for (int i = 0; i < device->frame_info_num; i++) {
        uvc_host_frame_info_t *frame_info = &device->frame_info[i];

        if ((frame_info->format == device->uvc_stream_format) &&
                (frame_info->h_res == width) &&
                (frame_info->v_res == height)) {
            if (!frame_info->interval_type) {
                if (interval <= frame_info->interval_max && interval >= frame_info->interval_min) {
                    if (!((interval - frame_info->interval_min) % frame_info->interval_step)) {
                        found = true;
                        break;
                    }
                }
            } else {
                for (int j = 0; j < frame_info->interval_type; j++) {
                    if (interval == frame_info->interval[j]) {
                        found = true;
                        break;
                    }
                }
            }
        }
    }

    if (!found) {
        return ESP_ERR_INVALID_ARG;
    }

    device->interval = interval;

    return ESP_OK;
}

static esp_err_t uvc_video_get_parm(struct esp_video *video, struct v4l2_streamparm *stream_parm, struct esp_video_stream *stream)
{
    struct uvc_video *device = VIDEO_PRIV_DATA(struct uvc_video *, video);
    struct v4l2_fract *time_per_frame = &stream_parm->parm.capture.timeperframe;

    ESP_RETURN_ON_FALSE(device->dev_addr, ESP_ERR_NOT_FOUND, TAG, "UVC device=%p is not connected", device);

    time_per_frame->numerator   = device->interval;
    time_per_frame->denominator = UVC_INTERVAL_DENOMINATOR;

    return ESP_OK;
}

static esp_err_t uvc_video_enum_framesizes(struct esp_video *video, struct v4l2_frmsizeenum *frmsize, struct esp_video_stream *stream)
{
    struct uvc_video *device = VIDEO_PRIV_DATA(struct uvc_video *, video);
    esp_err_t ret = ESP_ERR_INVALID_ARG;

    ESP_RETURN_ON_FALSE(device->dev_addr, ESP_ERR_NOT_FOUND, TAG, "UVC device=%p is not connected", device);

    enum uvc_host_stream_format uvc_format;
    ESP_RETURN_ON_ERROR(v4l2_to_uvc_format(frmsize->pixel_format, &uvc_format), TAG, "Failed to convert V4L2 format to UVC format");

    int uvc_fmt_resolution_index = -1;
    for (int i = 0; i < device->frame_info_num; i++) {
        if (device->frame_info[i].format == uvc_format) {
            uvc_fmt_resolution_index++;

            if (uvc_fmt_resolution_index == frmsize->index) {
                frmsize->type = V4L2_FRMSIZE_TYPE_DISCRETE;
                frmsize->discrete.width = device->frame_info[i].h_res;
                frmsize->discrete.height = device->frame_info[i].v_res;
                ret = ESP_OK;
                break;
            }
        }
    }

    return ret;
}

static esp_err_t uvc_video_enum_frameintervals(struct esp_video *video, struct v4l2_frmivalenum *frmival, struct esp_video_stream *stream)
{
    struct uvc_video *device = VIDEO_PRIV_DATA(struct uvc_video *, video);
    esp_err_t ret = ESP_ERR_INVALID_ARG;

    ESP_RETURN_ON_FALSE(device->dev_addr, ESP_ERR_NOT_FOUND, TAG, "UVC device=%p is not connected", device);

    enum uvc_host_stream_format uvc_format;
    ESP_RETURN_ON_ERROR(v4l2_to_uvc_format(frmival->pixel_format, &uvc_format), TAG, "Failed to convert V4L2 format to UVC format");

    for (int i = 0; i < device->frame_info_num; i++) {
        if ((device->frame_info[i].format == uvc_format) &&
                (device->frame_info[i].h_res == frmival->width) &&
                (device->frame_info[i].v_res == frmival->height)) {
            if (!device->frame_info[i].interval_type) {
                if (frmival->index != 0) {
                    return ESP_ERR_INVALID_ARG;
                }

                frmival->type = V4L2_FRMIVAL_TYPE_STEPWISE;
                frmival->stepwise.min.numerator = device->frame_info[i].interval_min;
                frmival->stepwise.min.denominator = UVC_INTERVAL_DENOMINATOR;
                frmival->stepwise.max.numerator = device->frame_info[i].interval_max;
                frmival->stepwise.max.denominator = UVC_INTERVAL_DENOMINATOR;
                frmival->stepwise.step.numerator = device->frame_info[i].interval_step;
                frmival->stepwise.step.denominator = UVC_INTERVAL_DENOMINATOR;
                ret = ESP_OK;
                break;
            } else {
                if (frmival->index >= device->frame_info[i].interval_type) {
                    return ESP_ERR_INVALID_ARG;
                }

                frmival->type = V4L2_FRMIVAL_TYPE_DISCRETE;
                frmival->discrete.numerator = device->frame_info[i].interval[frmival->index];
                frmival->discrete.denominator = UVC_INTERVAL_DENOMINATOR;
                ret = ESP_OK;
                break;
            }
        }
    }
    return ret;
}

static const struct esp_video_ops s_uvc_video_ops = {
    .init          = uvc_video_init,
    .deinit        = uvc_video_deinit,
    .start         = uvc_video_start,
    .stop          = uvc_video_stop,
    .enum_format   = uvc_video_enum_format,
    .set_format    = uvc_video_set_format,
    .notify        = uvc_video_notify,
    .set_parm      = uvc_video_set_parm,
    .get_parm      = uvc_video_get_parm,
    .enum_framesizes = uvc_video_enum_framesizes,
    .enum_frameintervals = uvc_video_enum_frameintervals,
};

esp_err_t esp_video_install_usb_uvc_driver(const esp_video_usb_uvc_device_config_t *cfg)
{
    esp_err_t ret;
    struct uvc_video_core *core;
    struct esp_video *video[ESP_VIDEO_USB_UVC_DEVICE_ID_NUM] = {0};
    uint32_t device_caps = V4L2_CAP_VIDEO_CAPTURE | V4L2_CAP_EXT_PIX_FORMAT | V4L2_CAP_STREAMING | V4L2_CAP_TIMEPERFRAME;
    uint32_t caps = device_caps | V4L2_CAP_DEVICE_CAPS;

    ESP_RETURN_ON_FALSE(cfg->uvc_dev_num > 0 && cfg->uvc_dev_num <= ESP_VIDEO_USB_UVC_DEVICE_ID_NUM, ESP_ERR_INVALID_ARG, TAG, "uvc_dev_num is out of range");

    core = heap_caps_calloc(1, sizeof(struct uvc_video_core) + sizeof(struct uvc_video) * cfg->uvc_dev_num, MALLOC_CAP_8BIT | MALLOC_CAP_INTERNAL);
    ESP_RETURN_ON_FALSE(core, ESP_ERR_NO_MEM, TAG, "Failed to allocate memory for uvc_video_core");

    core->uvc_video_num = cfg->uvc_dev_num;

    for (int i = 0; i < cfg->uvc_dev_num; i++) {
        char name[12];

        assert(snprintf(name, sizeof(name), UVC_NAME_PREFIX "%d", i) > 0);

        core->uvc_video[i].ready_sem = xSemaphoreCreateBinary();
        ESP_GOTO_ON_FALSE(core->uvc_video[i].ready_sem, ESP_ERR_NO_MEM, fail0, TAG, "Failed to create UVC device ready semaphore");
        core->uvc_video[i].mutex = xSemaphoreCreateMutex();
        ESP_GOTO_ON_FALSE(core->uvc_video[i].mutex, ESP_ERR_NO_MEM, fail0, TAG, "Failed to create UVC device mutex");

        video[i] = esp_video_create(name, ESP_VIDEO_USB_UVC_DEVICE_ID(i), &s_uvc_video_ops, &core->uvc_video[i], caps, device_caps);
        ESP_GOTO_ON_FALSE(video[i], ESP_ERR_NO_MEM, fail0, TAG, "Failed to create esp_video");
        core->uvc_video[i].video = video[i];
        core->uvc_video[i].core = core;
        esp_video_mark_removed(video[i]);
    }

    core->lock = (portMUX_TYPE)portMUX_INITIALIZER_UNLOCKED;

    const uvc_host_driver_config_t driver_config = {
        .driver_task_stack_size = cfg->task_stack,
        .driver_task_priority = cfg->task_priority,
        .xCoreID = cfg->task_affinity >= 0 ? cfg->task_affinity : tskNO_AFFINITY,
        .create_background_task = true,
        .event_cb = uvc_host_driver_event_callback,
        .user_ctx = core,
    };
    ESP_GOTO_ON_ERROR(uvc_host_install(&driver_config), fail0, TAG, "Failed to install UVC host driver");

    s_uvc_video_core = core;
    uvc_video_open_existing_monitors(core);

    return ESP_OK;

fail0:
    for (int i = 0; i < cfg->uvc_dev_num; i++) {
        if (video[i]) {
            if (core->uvc_video[i].ready_sem) {
                vSemaphoreDelete(core->uvc_video[i].ready_sem);
            }
            if (core->uvc_video[i].mutex) {
                vSemaphoreDelete(core->uvc_video[i].mutex);
            }

            esp_video_destroy(video[i]);
        }
    }
    free(core);
    return ret;
}

esp_err_t esp_video_uninstall_usb_uvc_driver(void)
{
    if (s_uvc_video_core) {
        struct uvc_video_core *core = s_uvc_video_core;

        for (int i = 0; i < core->uvc_video_num; i++) {
            struct esp_video *video;
            char name[12];

            assert(snprintf(name, sizeof(name), UVC_NAME_PREFIX "%d", i) > 0);

            video = esp_video_device_get_object(name);
            if (!video) {
                ESP_LOGW(TAG, "UVC device %s not found", name);
                return ESP_FAIL;
            }

            uvc_video_close_monitor(&core->uvc_video[i]);
            free(core->uvc_video[i].frame_info_cache);
            core->uvc_video[i].frame_info_cache = NULL;
            core->uvc_video[i].frame_info_cache_num = 0;
            esp_video_destroy(video);

            if (core->uvc_video[i].ready_sem) {
                vSemaphoreDelete(core->uvc_video[i].ready_sem);
            }
            if (core->uvc_video[i].mutex) {
                vSemaphoreDelete(core->uvc_video[i].mutex);
            }
        }

        free(s_uvc_video_core);
        s_uvc_video_core = NULL;
    }

    return uvc_host_uninstall();
}
