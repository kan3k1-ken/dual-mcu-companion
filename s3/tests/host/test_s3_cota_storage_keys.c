/* Use the existing independently decoded SDK/key fixture with the actual
 * production source compiled in its explicit read-only witness mode. */
#define main preservation_suite_main
#include "test_s3_cota_nvs_preserve.c"
#undef main

int main(void) {
    for (size_t prefix = 0U; prefix <= sizeof(golden); ++prefix) {
        fixture();
        memcpy(key_bytes, golden, prefix);
        expect(prefix == sizeof(golden) ? COMPANION_COTA_NVS_READY
                                        : COMPANION_COTA_NVS_CONFLICT_REJECTED,
               0U);
    }
    fixture();
    memcpy(key_bytes, golden, sizeof(golden));
    expect(COMPANION_COTA_NVS_READY, 0U);
    fresh_boot();
    expect(COMPANION_COTA_NVS_READY, 0U);
    for (size_t byte = 0U; byte < sizeof(golden); ++byte) {
        fixture();
        memcpy(key_bytes, golden, sizeof(golden));
        key_bytes[byte] ^= 1U;
        const companion_cota_nvs_preserve_status_t status = companion_cota_nvs_preserve_run();
        CHECK(status.result != COMPANION_COTA_NVS_READY && write_calls == 0U &&
              status.writes == 0U);
    }
    const unsigned tails[] = {68U, 255U, 256U, 4095U};
    for (size_t i = 0U; i < sizeof(tails) / sizeof(tails[0]); ++i) {
        fixture();
        memcpy(key_bytes, golden, sizeof(golden));
        key_bytes[tails[i]] = 0xfeU;
        expect(COMPANION_COTA_NVS_CONFLICT_REJECTED, 0U);
    }
    fixture();
    memcpy(key_bytes, golden, sizeof(golden));
    sdk_read_mismatch = true;
    expect(COMPANION_COTA_NVS_WRITE_UNCERTAIN, 0U);
    printf("%s: read-only keys %u scenarios, %u checks, %u failures; no writes\n",
           failures == 0U ? "PASS" : "FAIL", cases, checks, failures);
    return failures == 0U ? EXIT_SUCCESS : EXIT_FAILURE;
}
