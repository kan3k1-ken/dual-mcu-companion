#ifndef COTA_TRIAL_NVS_STUB_H
#define COTA_TRIAL_NVS_STUB_H
#include <stddef.h>
#include <stdint.h>
typedef uint32_t nvs_handle_t;
typedef int esp_err_t;
enum {
    ESP_OK = 0,
    ESP_ERR_NVS_NOT_FOUND = -1,
    ESP_ERR_FAIL = -2,
    NVS_READONLY = 0,
    NVS_READWRITE = 1
};
esp_err_t nvs_open(const char *name, int mode, nvs_handle_t *handle);
void nvs_close(nvs_handle_t handle);
esp_err_t nvs_get_blob(nvs_handle_t handle, const char *key, void *out, size_t *bytes);
esp_err_t nvs_set_blob(nvs_handle_t handle, const char *key, const void *in, size_t bytes);
esp_err_t nvs_commit(nvs_handle_t handle);
#endif
