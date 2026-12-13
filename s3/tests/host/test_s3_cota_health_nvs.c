#include "s3_cota_health_nvs.h"
#include "esp_secure_boot.h"
#include "esp_flash_encrypt.h"

#include <stdio.h>
#include <string.h>

static unsigned checks, failures, writes, commits, opens;
static bool boot_secure = true, flash_encrypted = true, release_mode = true;
static bool present[2], pending, commit_fails;
static uint8_t stored[2][COMPANION_S3_COTA_HEALTH_RECORD_BYTES], staged[sizeof(stored[0])];
static unsigned pending_slot;
#define CHECK(value)                                                                               \
    do {                                                                                           \
        ++checks;                                                                                  \
        if (!(value)) {                                                                            \
            ++failures;                                                                            \
            fprintf(stderr, "line %d: %s\n", __LINE__, #value);                                    \
        }                                                                                          \
    } while (0)

bool esp_secure_boot_enabled(void) { return boot_secure; }
bool esp_flash_encryption_enabled(void) { return flash_encrypted; }
int esp_get_flash_encryption_mode(void) {
    return release_mode ? ESP_FLASH_ENC_MODE_RELEASE : ESP_FLASH_ENC_MODE_DISABLED;
}
esp_err_t nvs_open(const char *name, int mode, nvs_handle_t *handle) {
    CHECK(strcmp(name, "cota_health") == 0);
    ++opens;
    *handle = 1U;
    return mode == NVS_READONLY && !present[0] && !present[1] ? ESP_ERR_NVS_NOT_FOUND : ESP_OK;
}
void nvs_close(nvs_handle_t handle) { CHECK(handle == 1U); }
esp_err_t nvs_get_blob(nvs_handle_t handle, const char *key, void *out, size_t *bytes) {
    CHECK(handle == 1U);
    const unsigned slot = strcmp(key, "baseline0") == 0 ? 0U : 1U;
    if (!present[slot]) {
        return ESP_ERR_NVS_NOT_FOUND;
    }
    CHECK(*bytes == sizeof(stored[slot]));
    memcpy(out, stored[slot], *bytes);
    return ESP_OK;
}
esp_err_t nvs_set_blob(nvs_handle_t handle, const char *key, const void *in, size_t bytes) {
    CHECK(handle == 1U && bytes == sizeof(staged));
    pending_slot = strcmp(key, "baseline0") == 0 ? 0U : 1U;
    pending = true;
    memcpy(staged, in, bytes);
    ++writes;
    return ESP_OK;
}
esp_err_t nvs_commit(nvs_handle_t handle) {
    CHECK(handle == 1U && pending);
    ++commits;
    if (commit_fails) {
        return ESP_ERR_FAIL;
    }
    memcpy(stored[pending_slot], staged, sizeof(staged));
    present[pending_slot] = true;
    pending = false;
    return ESP_OK;
}

int main(void) {
    companion_s3_cota_health_nvs_t target = {0}, restarted = {0};
    companion_s3_cota_health_identity_t id = {.transaction = 7U};
    memset(id.source_sha256, 0x11, 32U);
    memset(id.package_sha256, 0x22, 32U);
    memset(id.manifest_sha256, 0x33, 32U);
#ifdef COTA_HEALTH_NVS_DEVELOPMENT_TEST
    CHECK(!companion_s3_cota_health_nvs_open(&target));
    CHECK(opens == 0U && writes == 0U && commits == 0U);
    (void)restarted;
    (void)id;
#else
    for (unsigned gate = 0U; gate < 3U; ++gate) {
        boot_secure = gate != 0U;
        flash_encrypted = gate != 1U;
        release_mode = gate != 2U;
        CHECK(!companion_s3_cota_health_nvs_open(&target));
        CHECK(opens == 0U && writes == 0U && commits == 0U);
    }
    boot_secure = flash_encrypted = release_mode = true;
    CHECK(companion_s3_cota_health_nvs_open(&target));
    CHECK(writes == 0U && commits == 0U);
    CHECK(companion_s3_cota_runtime_health_observe(&target.owner, 0xffU, 0xffU, 1000U));
    CHECK(companion_s3_cota_runtime_health_bind_source(&target.owner, &id, true, 1000U));
    CHECK(writes == 1U && commits == 1U);
    companion_s3_cota_health_nvs_close(&target);
    CHECK(companion_s3_cota_health_nvs_open(&restarted));
    CHECK(companion_s3_cota_runtime_health_bound(&restarted.owner, &id));
    CHECK(!companion_s3_cota_runtime_health_healthy(&restarted.owner, &id, 1000U));
    CHECK(companion_s3_cota_runtime_health_observe(&restarted.owner, 0xffU, 0xffU, 1000U));
    ++id.transaction;
    release_mode = false;
    CHECK(!companion_s3_cota_runtime_health_bind_source(&restarted.owner, &id, true, 1000U));
    CHECK(writes == 1U && commits == 1U);
    companion_s3_cota_health_nvs_close(&restarted);
    release_mode = true;
    CHECK(companion_s3_cota_health_nvs_open(&target));
    CHECK(companion_s3_cota_runtime_health_observe(&target.owner, 0xffU, 0xffU, 1000U));
    commit_fails = true;
    CHECK(!companion_s3_cota_runtime_health_bind_source(&target.owner, &id, true, 1000U));
    CHECK(target.owner.faulted && target.pending);
    const unsigned attempted_writes = writes;
    CHECK(!companion_s3_cota_runtime_health_bind_source(&target.owner, &id, true, 1000U));
    CHECK(writes == attempted_writes);
    companion_s3_cota_health_nvs_close(&target);
#endif
    printf("S3 actual protected health NVS: %u checks, %u failures\n", checks, failures);
    return failures == 0U ? 0 : 1;
}
