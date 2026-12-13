#include "ov2640_esp_camera_adapter.h"

#include "driver/ledc.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_camera.h"
#include "esp_err.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_task_wdt.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include <stddef.h>
#include <string.h>

#define COMPANION_S3_CAMERA_INIT_TIMEOUT_MS (30000U)
#define COMPANION_S3_CAMERA_INIT_POLL_MS (100U)
#define COMPANION_S3_CAMERA_SCCB_PROBE_TIMEOUT_MS (50U)
#define COMPANION_S3_CAMERA_INIT_TASK_STACK (8192U)
#define COMPANION_S3_CAMERA_SCCB_PORT (1)
#define COMPANION_S3_CAMERA_SCCB_ADDRESS (0x30U)

static const char *TAG = "s3_camera_adapter";

typedef struct {
    camera_config_t config;
    SemaphoreHandle_t done;
    esp_err_t result;
    bool in_flight;
} camera_init_request_t;

static StaticSemaphore_t camera_init_done_storage;
static camera_init_request_t camera_init_request;

static bool camera_sccb_probe(const companion_s3_ov2640_target_config_t *config) {
    i2c_master_bus_handle_t bus = NULL;
    i2c_master_dev_handle_t device = NULL;
    const i2c_master_bus_config_t bus_config = {
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .i2c_port = COMPANION_S3_CAMERA_SCCB_PORT,
        .scl_io_num = config->sioc_gpio,
        .sda_io_num = config->siod_gpio,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    const esp_err_t install_result = i2c_new_master_bus(&bus_config, &bus);
    esp_err_t probe_result;
    esp_err_t device_result;
    esp_err_t register_result;
    esp_err_t delete_result;
    uint8_t register_address = 0x0AU;
    uint8_t register_values[2] = {0U, 0U};
    const i2c_device_config_t device_config = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = COMPANION_S3_CAMERA_SCCB_ADDRESS,
        .scl_speed_hz = 100000U,
    };

    if (install_result != ESP_OK || bus == NULL) {
        ESP_LOGW(TAG, "SCCB pre-probe bus init failed: %s", esp_err_to_name(install_result));
        return false;
    }
    probe_result = i2c_master_probe(bus, COMPANION_S3_CAMERA_SCCB_ADDRESS,
                                    COMPANION_S3_CAMERA_SCCB_PROBE_TIMEOUT_MS);
    if (probe_result != ESP_OK) {
        delete_result = i2c_del_master_bus(bus);
        if (delete_result != ESP_OK) {
            ESP_LOGW(TAG, "SCCB pre-probe bus cleanup failed: %s", esp_err_to_name(delete_result));
        }
        ESP_LOGW(TAG, "OV2640 SCCB pre-probe failed: %s", esp_err_to_name(probe_result));
        return false;
    }
    device_result = i2c_master_bus_add_device(bus, &device_config, &device);
    if (device_result == ESP_OK && device != NULL) {
        /* Match official ov2640_detect: a previous capture can leave the DSP bank selected. */
        const uint8_t sensor_bank[] = {0xFFU, 0x01U};
        register_result = i2c_master_transmit(device, sensor_bank, sizeof(sensor_bank),
                                              COMPANION_S3_CAMERA_SCCB_PROBE_TIMEOUT_MS);
        if (register_result == ESP_OK) {
            register_result = i2c_master_transmit_receive(
                device, &register_address, sizeof(register_address), register_values,
                sizeof(register_values), COMPANION_S3_CAMERA_SCCB_PROBE_TIMEOUT_MS);
        }
    } else {
        register_result = device_result;
    }
    if (device != NULL) {
        const esp_err_t remove_result = i2c_master_bus_rm_device(device);
        if (remove_result != ESP_OK) {
            ESP_LOGW(TAG, "SCCB pre-probe device cleanup failed: %s",
                     esp_err_to_name(remove_result));
        }
    }
    delete_result = i2c_del_master_bus(bus);
    if (delete_result != ESP_OK) {
        ESP_LOGW(TAG, "SCCB pre-probe bus cleanup failed: %s", esp_err_to_name(delete_result));
    }
    if (register_result != ESP_OK || register_values[0] != 0x26U) {
        ESP_LOGW(TAG, "OV2640 PID pre-probe failed err=%s pid=0x%02x ver=0x%02x",
                 esp_err_to_name(register_result), register_values[0], register_values[1]);
        return false;
    }
    ESP_LOGI(TAG, "OV2640 PID pre-probe ok pid=0x%02x ver=0x%02x", register_values[0],
             register_values[1]);
    return true;
}

/* SCCB probing can spend up to one timeout per supported sensor address. Keep
 * that untrusted physical wait out of the main service task so a disconnected
 * or unpowered camera cannot starve its watchdog. */
static void camera_init_worker(void *argument) {
    camera_init_request_t *request = argument;

    if (request == NULL) {
        vTaskDelete(NULL);
        return;
    }
    request->result = esp_camera_init(&request->config);
    request->in_flight = false;
    (void)xSemaphoreGive(request->done);
    vTaskDelete(NULL);
}

static framesize_t frame_size_from_config(companion_s3_ov2640_frame_size_t frame_size) {
    return frame_size == COMPANION_S3_OV2640_FRAME_VGA ? FRAMESIZE_VGA : FRAMESIZE_QVGA;
}

static bool adapter_start(void *context) {
    companion_s3_ov2640_esp_camera_adapter_t *adapter = context;
    camera_config_t config;
    TickType_t wait_started;

    if (adapter == NULL || adapter->initialized ||
        !companion_s3_ov2640_target_can_start(&adapter->config)) {
        return false;
    }
    ESP_LOGI(TAG, "camera memory before init dma_free=%u dma_largest=%u psram_free=%u",
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_DMA),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_DMA),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    config = (camera_config_t){
        .pin_pwdn = adapter->config.pwdn_gpio,
        .pin_reset = adapter->config.reset_gpio,
        .pin_xclk = adapter->config.xclk_gpio,
        .pin_sccb_sda = adapter->config.siod_gpio,
        .pin_sccb_scl = adapter->config.sioc_gpio,
        .pin_d7 = adapter->config.data_gpio[7],
        .pin_d6 = adapter->config.data_gpio[6],
        .pin_d5 = adapter->config.data_gpio[5],
        .pin_d4 = adapter->config.data_gpio[4],
        .pin_d3 = adapter->config.data_gpio[3],
        .pin_d2 = adapter->config.data_gpio[2],
        .pin_d1 = adapter->config.data_gpio[1],
        .pin_d0 = adapter->config.data_gpio[0],
        .pin_vsync = adapter->config.vsync_gpio,
        .pin_href = adapter->config.href_gpio,
        .pin_pclk = adapter->config.pclk_gpio,
        .xclk_freq_hz = (int)adapter->config.xclk_hz,
        .ledc_timer = LEDC_TIMER_0,
        .ledc_channel = LEDC_CHANNEL_0,
        .pixel_format = PIXFORMAT_JPEG,
        .frame_size = frame_size_from_config(adapter->config.frame_size),
        .jpeg_quality = adapter->config.jpeg_quality,
        .fb_count = adapter->config.frame_buffer_count,
        .fb_location = CAMERA_FB_IN_PSRAM,
        .grab_mode = CAMERA_GRAB_WHEN_EMPTY,
    };
    if (!camera_sccb_probe(&adapter->config)) {
        ESP_LOGW(TAG, "camera absent at SCCB address 0x%02x; capture remains disabled",
                 COMPANION_S3_CAMERA_SCCB_ADDRESS);
        return false;
    }
    if (camera_init_request.done == NULL) {
        camera_init_request.done = xSemaphoreCreateBinaryStatic(&camera_init_done_storage);
    }
    if (camera_init_request.done == NULL || camera_init_request.in_flight) {
        return false;
    }
    camera_init_request.config = config;
    camera_init_request.result = ESP_FAIL;
    camera_init_request.in_flight = true;
    if (xTaskCreate(camera_init_worker, "s3_cam_init", COMPANION_S3_CAMERA_INIT_TASK_STACK,
                    &camera_init_request, 4U, NULL) != pdPASS) {
        camera_init_request.in_flight = false;
        ESP_LOGE(TAG, "camera init task creation failed");
        return false;
    }
    wait_started = xTaskGetTickCount();
    for (;;) {
        if (xSemaphoreTake(camera_init_request.done,
                           pdMS_TO_TICKS(COMPANION_S3_CAMERA_INIT_POLL_MS)) == pdTRUE) {
            break;
        }
        const uint32_t camera_init_elapsed_ms =
            (uint32_t)((xTaskGetTickCount() - wait_started) * portTICK_PERIOD_MS);
        {
            /* esp_task_wdt_reset() logs internally when the current task is
             * not subscribed, so query status before calling it. */
            const esp_err_t watchdog_status = esp_task_wdt_status(NULL);
            if (watchdog_status == ESP_OK) {
                const esp_err_t watchdog_result = esp_task_wdt_reset();
                if (watchdog_result != ESP_OK) {
                    ESP_LOGW(TAG, "camera init watchdog refresh failed: %s",
                             esp_err_to_name(watchdog_result));
                }
            } else if (watchdog_status != ESP_ERR_INVALID_STATE &&
                       watchdog_status != ESP_ERR_NOT_FOUND) {
                ESP_LOGW(TAG, "camera init watchdog status failed: %s",
                         esp_err_to_name(watchdog_status));
            }
        }
        if (camera_init_elapsed_ms >= COMPANION_S3_CAMERA_INIT_TIMEOUT_MS) {
            /* The worker owns the driver call. Do not touch esp_camera state after
             * a timeout; this adapter remains quarantined for the current boot. */
            ESP_LOGE(TAG, "camera init timed out after %u ms; keeping capture disabled",
                     (unsigned)camera_init_elapsed_ms);
            return false;
        }
    }
    if (camera_init_request.result != ESP_OK) {
        ESP_LOGW(TAG, "camera init failed: %s", esp_err_to_name(camera_init_request.result));
        return false;
    }
    adapter->initialized = true;
    sensor_t *sensor = esp_camera_sensor_get();
    if (sensor != NULL) {
        /* The direct OV2640 module is underexposed in the product enclosure.
         * Keep
         * automatic exposure/white-balance/gain enabled, then apply a
         * bounded positive
         * brightness/contrast bias before the first frame. */
        (void)sensor->set_brightness(sensor, 1);
        (void)sensor->set_contrast(sensor, 1);
        (void)sensor->set_saturation(sensor, 0);
        (void)sensor->set_whitebal(sensor, 1);
        (void)sensor->set_exposure_ctrl(sensor, 1);
        (void)sensor->set_gain_ctrl(sensor, 1);
        (void)sensor->set_gainceiling(sensor, GAINCEILING_4X);
        ESP_LOGI(TAG, "camera color awb=%d awb_gain=%d wb_mode=%d aec=%d agc=%d effect=%d",
                 sensor->status.awb, sensor->status.awb_gain, sensor->status.wb_mode,
                 sensor->status.aec, sensor->status.agc, sensor->status.special_effect);
    }
    ESP_LOGI(TAG, "camera memory active dma_free=%u dma_largest=%u stack_free=%u",
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_DMA),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_DMA),
             (unsigned)uxTaskGetStackHighWaterMark(NULL));
    return true;
}

static bool adapter_capture(void *context, void *buffer, size_t capacity, size_t *length) {
    companion_s3_ov2640_esp_camera_adapter_t *adapter = context;
    camera_fb_t *frame;

    if (length != NULL) {
        *length = 0U;
    }
    if (adapter == NULL || !adapter->initialized || buffer == NULL || length == NULL) {
        return false;
    }
    frame = esp_camera_fb_get();
    if (frame == NULL || frame->buf == NULL || frame->len == 0U || frame->len > capacity) {
        if (frame != NULL) {
            esp_camera_fb_return(frame);
        }
        return false;
    }
    (void)memcpy(buffer, frame->buf, frame->len);
    *length = frame->len;
    esp_camera_fb_return(frame);
    ESP_LOGI(TAG, "camera frame copied bytes=%u", (unsigned)*length);
    return true;
}

static bool adapter_stop(void *context) {
    companion_s3_ov2640_esp_camera_adapter_t *adapter = context;
    const esp_err_t result =
        adapter == NULL || !adapter->initialized ? ESP_ERR_INVALID_STATE : esp_camera_deinit();

    if (result != ESP_OK) {
        return false;
    }
    adapter->initialized = false;
    ESP_LOGI(TAG, "camera memory stopped dma_free=%u dma_largest=%u",
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_DMA),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_DMA));
    return true;
}

static bool adapter_deinit(void *context) {
    companion_s3_ov2640_esp_camera_adapter_t *adapter = context;

    if (adapter == NULL) {
        return false;
    }
    return !adapter->initialized || adapter_stop(adapter);
}

static const companion_s3_camera_target_ops_t OPS = {
    .init = adapter_start,
    .capture = adapter_capture,
    .stop = adapter_stop,
    .deinit = adapter_deinit,
};

bool companion_s3_ov2640_esp_camera_adapter_init(
    companion_s3_ov2640_esp_camera_adapter_t *adapter,
    const companion_s3_ov2640_target_config_t *config) {
    if (adapter == NULL || !companion_s3_ov2640_target_config_valid(config)) {
        return false;
    }
    *adapter = (companion_s3_ov2640_esp_camera_adapter_t){
        .config = *config,
        .initialized = false,
    };
    return true;
}

const companion_s3_camera_target_ops_t *companion_s3_ov2640_esp_camera_adapter_ops(void) {
    return &OPS;
}
