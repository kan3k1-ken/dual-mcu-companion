#include "u5_boot_recovery.h"
#include "u5_ota_partitions.h"

#include <assert.h>
#include <string.h>

typedef struct {
    uint32_t erased;
    uint32_t written;
    bool fail_erase;
    bool fail_write;
    bool corrupt_read;
    uint8_t flash[COMPANION_U5_OTA_SECONDARY_BYTES];
} fake_flash_t;

static int pending_result;
static int pending_calls;

static int set_pending(int permanent) {
    assert(permanent == 0);
    pending_calls++;
    return pending_result;
}

static bool erase_flash(void *context, uint32_t address, uint32_t bytes) {
    fake_flash_t *flash = context;
    assert(address == COMPANION_U5_OTA_SECONDARY_START);
    assert(bytes == COMPANION_U5_OTA_SECONDARY_BYTES);
    if (flash->fail_erase)
        return false;
    memset(flash->flash, 0xFF, bytes);
    flash->erased++;
    return true;
}

static bool write_flash(void *context, uint32_t address, const uint8_t *bytes, size_t length) {
    fake_flash_t *flash = context;
    const uint32_t offset = address - COMPANION_U5_OTA_SECONDARY_START;
    assert(address >= COMPANION_U5_OTA_SECONDARY_START);
    assert(offset % COMPANION_U5_OTA_FLASH_PROGRAM_BYTES == 0U);
    assert(length == COMPANION_U5_OTA_FLASH_PROGRAM_BYTES);
    assert(offset <= sizeof(flash->flash) - length);
    if (flash->fail_write)
        return false;
    for (size_t index = 0U; index < length; ++index) {
        assert(flash->flash[offset + index] == UINT8_MAX);
    }
    memcpy(&flash->flash[address - COMPANION_U5_OTA_SECONDARY_START], bytes, length);
    flash->written += (uint32_t)length;
    return true;
}

static bool read_flash(void *context, uint32_t address, uint8_t *bytes, size_t length) {
    fake_flash_t *flash = context;
    memcpy(bytes, &flash->flash[address - COMPANION_U5_OTA_SECONDARY_START], length);
    if (flash->corrupt_read && length > 0U)
        bytes[0] ^= 1U;
    return true;
}

static uint32_t crc32(const uint8_t *data, size_t length) {
    uint32_t crc = 0xFFFFFFFFUL;
    size_t index;
    uint8_t bit;
    for (index = 0U; index < length; ++index) {
        crc ^= data[index];
        for (bit = 0U; bit < 8U; ++bit)
            crc = (crc & 1U) != 0U ? (crc >> 1U) ^ 0xEDB88320UL : crc >> 1U;
    }
    return crc ^ 0xFFFFFFFFUL;
}

static size_t frame(uint8_t *out, uint32_t sequence, uint32_t offset, uint8_t fill) {
    uint16_t index;
    out[0] = COMPANION_U5_OTA_TRANSPORT_SOF;
    out[1] = COMPANION_U5_OTA_FRAME_DATA;
    for (index = 0U; index < 4U; ++index) {
        out[2U + index] = (uint8_t)(sequence >> (8U * index));
        out[6U + index] = (uint8_t)(offset >> (8U * index));
    }
    out[10] = 0U;
    out[11] = 2U;
    memset(&out[12], fill, 512U);
    const uint32_t crc = crc32(&out[1], 523U);
    for (index = 0U; index < 4U; ++index)
        out[524U + index] = (uint8_t)(crc >> (8U * index));
    return 528U;
}

static companion_u5_boot_recovery_event_t feed(companion_u5_boot_recovery_t *recovery,
                                               const uint8_t *bytes, size_t length) {
    companion_u5_boot_recovery_event_t event = {0};
    size_t index;
    for (index = 0U; index < length; ++index) {
        const companion_u5_boot_recovery_event_t next =
            companion_u5_boot_recovery_feed(recovery, bytes[index]);
        if (next.kind != COMPANION_U5_BOOT_RECOVERY_EVENT_NONE)
            event = next;
    }
    return event;
}

int main(void) {
    static fake_flash_t flash;
    companion_u5_boot_recovery_t recovery;
    const companion_u5_ota_staging_backend_t backend = {
        .context = &flash, .erase = erase_flash, .write = write_flash, .read = read_flash};
    uint8_t bytes[528];
    uint8_t diagnostic[6];
    companion_u5_boot_recovery_event_t event;
    uint32_t sequence;

    companion_u5_boot_recovery_entry_t entry = {0};
    uint8_t request[COMPANION_U5_OTA_CONTROL_FRAME_BYTES];
    assert(companion_u5_boot_recovery_entry_window_open(100U, 100U));
    assert(companion_u5_boot_recovery_entry_window_open(100U, 349U));
    assert(!companion_u5_boot_recovery_entry_window_open(100U, 350U));
    assert(companion_u5_boot_recovery_entry_window_open(UINT32_MAX - 100U, 148U));
    assert(!companion_u5_boot_recovery_entry_window_open(UINT32_MAX - 100U, 149U));
    assert(!companion_u5_boot_recovery_entry_feed(NULL, 0U));
    assert(companion_u5_ota_transport_encode_control(request, COMPANION_U5_OTA_FRAME_NACK,
                                                     COMPANION_U5_BOOT_RECOVERY_ENTRY_VALUE) ==
           sizeof(request));
    for (size_t damaged = 0U; damaged < sizeof(request); ++damaged) {
        entry = (companion_u5_boot_recovery_entry_t){0};
        for (size_t i = 0U; i < sizeof(request); ++i)
            assert(!companion_u5_boot_recovery_entry_feed(&entry,
                                                          request[i] ^ (i == damaged ? 1U : 0U)));
    }
    entry = (companion_u5_boot_recovery_entry_t){0};
    for (size_t i = 0U; i < 37U; ++i)
        assert(!companion_u5_boot_recovery_entry_feed(&entry, 0xA5U));
    for (size_t i = 0U; i < sizeof(request); ++i)
        assert(companion_u5_boot_recovery_entry_feed(&entry, request[i]) ==
               (i + 1U == sizeof(request)));
    assert(flash.erased == 0U && flash.written == 0U);

    const companion_u5_ota_frame_type_t wrong_types[] = {COMPANION_U5_OTA_FRAME_ACK,
                                                         COMPANION_U5_OTA_FRAME_RATE};
    for (size_t j = 0U; j < sizeof(wrong_types) / sizeof(wrong_types[0]); ++j) {
        entry = (companion_u5_boot_recovery_entry_t){0};
        assert(companion_u5_ota_transport_encode_control(request, wrong_types[j],
                                                         COMPANION_U5_BOOT_RECOVERY_ENTRY_VALUE) ==
               sizeof(request));
        for (size_t i = 0U; i < sizeof(request); ++i)
            assert(!companion_u5_boot_recovery_entry_feed(&entry, request[i]));
    }
    entry = (companion_u5_boot_recovery_entry_t){0};
    assert(companion_u5_ota_transport_encode_control(request, COMPANION_U5_OTA_FRAME_NACK,
                                                     COMPANION_U5_BOOT_RECOVERY_ENTRY_VALUE + 1U) ==
           sizeof(request));
    for (size_t i = 0U; i < sizeof(request); ++i)
        assert(!companion_u5_boot_recovery_entry_feed(&entry, request[i]));

    assert(!companion_u5_boot_recovery_pin_requests(0U));
    assert(companion_u5_boot_recovery_pin_requests(UINT32_C(1) << 3U));
    assert(companion_u5_boot_recovery_pin_requests(UINT32_MAX));
    pending_calls = 0;
    assert(!companion_u5_boot_recovery_request_test_swap(false, set_pending));
    assert(!companion_u5_boot_recovery_request_test_swap(true, NULL));
    assert(pending_calls == 0);
    pending_result = -1;
    assert(!companion_u5_boot_recovery_request_test_swap(true, set_pending));
    assert(pending_calls == 1);
    pending_result = 0;
    assert(companion_u5_boot_recovery_request_test_swap(true, set_pending));
    assert(pending_calls == 2);
    assert(companion_u5_boot_recovery_encode_diagnostic(diagnostic, UINT32_C(0x424F0006)) == 6U);
    assert(diagnostic[0] == 0xB0U && diagnostic[1] == 0x0DU && diagnostic[2] == 0x06U &&
           diagnostic[3] == 0x00U && diagnostic[4] == 0x4FU && diagnostic[5] == 0x42U);
    assert(companion_u5_boot_recovery_encode_diagnostic(NULL, 0U) == 0U);

    companion_u5_boot_recovery_init(&recovery, &backend);
    assert(flash.erased == 0U);
    assert(feed(&recovery, bytes, frame(bytes, 1U, 512U, 0x22U)).kind ==
           COMPANION_U5_BOOT_RECOVERY_EVENT_NACK);
    assert(flash.erased == 0U);

    event = feed(&recovery, bytes, frame(bytes, 0U, 0U, 0x11U));
    assert(event.kind == COMPANION_U5_BOOT_RECOVERY_EVENT_ACK && event.sequence == 0U);
    assert(flash.erased == 1U && flash.written == 512U);
    event = feed(&recovery, bytes, frame(bytes, 0U, 0U, 0x11U));
    assert(event.kind == COMPANION_U5_BOOT_RECOVERY_EVENT_ACK && flash.written == 512U);
    bytes[20] ^= 1U;
    assert(feed(&recovery, bytes, 528U).kind == COMPANION_U5_BOOT_RECOVERY_EVENT_NACK);

    event = feed(&recovery, bytes, frame(bytes, 0U, 0U, 0x12U));
    assert(event.kind == COMPANION_U5_BOOT_RECOVERY_EVENT_FATAL && recovery.faulted);

    memset(&flash, 0, sizeof(flash));
    companion_u5_boot_recovery_init(&recovery, &backend);
    event = feed(&recovery, bytes, frame(bytes, 0U, 0U, 0x11U));
    assert(event.kind == COMPANION_U5_BOOT_RECOVERY_EVENT_ACK);

    for (sequence = 1U; sequence < COMPANION_U5_OTA_SECONDARY_BYTES / 512U; ++sequence) {
        event = feed(&recovery, bytes, frame(bytes, sequence, sequence * 512U, (uint8_t)sequence));
    }
    assert(event.kind == COMPANION_U5_BOOT_RECOVERY_EVENT_COMPLETE);
    assert(recovery.staging.complete && flash.erased == 1U);
    for (uint32_t offset = 0U; offset < COMPANION_U5_OTA_SECONDARY_BYTES; ++offset) {
        const uint8_t expected = offset < 512U ? 0x11U : (uint8_t)(offset / 512U);
        assert(flash.flash[offset] == expected);
    }

    memset(&flash, 0, sizeof(flash));
    flash.fail_write = true;
    companion_u5_boot_recovery_init(&recovery, &backend);
    event = feed(&recovery, bytes, frame(bytes, 0U, 0U, 0x33U));
    assert(event.kind == COMPANION_U5_BOOT_RECOVERY_EVENT_FATAL && recovery.faulted);
    assert(feed(&recovery, bytes, frame(bytes, 0U, 0U, 0x33U)).kind ==
           COMPANION_U5_BOOT_RECOVERY_EVENT_FATAL);

    memset(&flash, 0, sizeof(flash));
    flash.fail_erase = true;
    companion_u5_boot_recovery_init(&recovery, &backend);
    assert(feed(&recovery, bytes, frame(bytes, 0U, 0U, 0x44U)).kind ==
           COMPANION_U5_BOOT_RECOVERY_EVENT_FATAL);

    memset(&flash, 0, sizeof(flash));
    flash.corrupt_read = true;
    companion_u5_boot_recovery_init(&recovery, &backend);
    assert(feed(&recovery, bytes, frame(bytes, 0U, 0U, 0x55U)).kind ==
           COMPANION_U5_BOOT_RECOVERY_EVENT_FATAL);
    return 0;
}
