#include "u5_ili9341_transport.h"

#include <stddef.h>

volatile uint32_t g_u5_lcd_init_step;

#define ILI9341_CMD_COLUMN_ADDRESS_SET 0x2AU
#define ILI9341_CMD_PAGE_ADDRESS_SET 0x2BU
#define ILI9341_CMD_MEMORY_WRITE 0x2CU

static bool write_command_data(companion_u5_ili9341_transport_t *transport, uint8_t command,
                               const uint8_t *data, uint32_t data_count) {
    if (!transport->set_data_mode(transport->context, false) ||
        !transport->write_blocking(transport->context, &command, 1U)) {
        return false;
    }
    if (data_count == 0U) {
        return true;
    }
    return transport->set_data_mode(transport->context, true) &&
           transport->write_blocking(transport->context, data, data_count);
}

static bool write_command_only(companion_u5_ili9341_transport_t *transport, uint8_t command) {
    return write_command_data(transport, command, NULL, 0U);
}

static bool write_command(companion_u5_ili9341_transport_t *transport, uint8_t command) {
    return transport->set_data_mode(transport->context, false) &&
           transport->write_blocking(transport->context, &command, 1U);
}

bool companion_u5_ili9341_initialize(companion_u5_ili9341_transport_t *transport,
                                     companion_u5_ili9341_delay_ms_fn delay_ms) {
    static const uint8_t cf[] = {0x00U, 0xC1U, 0x30U};
    static const uint8_t ed[] = {0x64U, 0x03U, 0x12U, 0x81U};
    static const uint8_t e8[] = {0x85U, 0x10U, 0x7AU};
    static const uint8_t cb[] = {0x39U, 0x2CU, 0x00U, 0x34U, 0x02U};
    static const uint8_t f7[] = {0x20U};
    static const uint8_t ea[] = {0x00U, 0x00U};
    static const uint8_t c0[] = {0x1BU};
    static const uint8_t c1[] = {0x01U};
    static const uint8_t c5[] = {0x30U, 0x30U};
    static const uint8_t c7[] = {0xB7U};
    static const uint8_t b1[] = {0x00U, 0x10U};
    static const uint8_t b6[] = {0x0AU, 0xA2U};
    static const uint8_t f2[] = {0x00U};
    static const uint8_t gamma_curve[] = {0x01U};
    static const uint8_t e0[] = {0x0FU, 0x2AU, 0x28U, 0x08U, 0x0EU, 0x08U, 0x54U, 0xA9U,
                                 0x43U, 0x0AU, 0x0FU, 0x00U, 0x00U, 0x00U, 0x00U};
    static const uint8_t e1[] = {0x00U, 0x15U, 0x17U, 0x07U, 0x11U, 0x06U, 0x2BU, 0x56U,
                                 0x3CU, 0x05U, 0x10U, 0x0FU, 0x3FU, 0x3FU, 0x0FU};
    static const uint8_t b5[] = {0x00U};
    static const uint8_t pixel_format[] = {0x55U};
    /* MV=1 exchanges the controller's native 240x320 axes into the board's
     * landscape 320x240 logical framebuffer. */
    /* The vendor reference's final D2U_L2R landscape value is 0xA8:
     * MY=1, MX=0, MV=1, BGR=1.  0x48 omits MY and leaves the panel scanning
     * the opposite physical row direction, which manifests as vertical bars
     * when the logical LVGL landscape window is flushed. */
    static const uint8_t memory_access[] = {0xA8U};
    /* The controller's reset orientation is native portrait (240 columns x
     * 320 rows).  Match the vendor sequence before applying MADCTL, then
     * program the final landscape windows below after MADCTL is active. */
    static const uint8_t row_window[] = {0x00U, 0x00U, 0x01U, 0x3FU};
    static const uint8_t column_window[] = {0x00U, 0x00U, 0x00U, 0xEFU};
    static const uint8_t landscape_column_window[] = {0x00U, 0x00U, 0x01U, 0x3FU};
    static const uint8_t landscape_row_window[] = {0x00U, 0x00U, 0x00U, 0xEFU};

    if (transport == NULL || transport->set_data_mode == NULL ||
        transport->write_blocking == NULL || delay_ms == NULL) {
        return false;
    }
    g_u5_lcd_init_step = 1U;
#define ILI9341_INIT_WRITE(command, data, count, step)                                             \
    do {                                                                                           \
        if (!write_command_data(transport, (command), (data), (count))) {                          \
            return false;                                                                          \
        }                                                                                          \
        g_u5_lcd_init_step = (step);                                                               \
    } while (0)
    ILI9341_INIT_WRITE(0xCFU, cf, sizeof(cf), 2U);
    ILI9341_INIT_WRITE(0xEDU, ed, sizeof(ed), 3U);
    ILI9341_INIT_WRITE(0xE8U, e8, sizeof(e8), 4U);
    ILI9341_INIT_WRITE(0xCBU, cb, sizeof(cb), 5U);
    ILI9341_INIT_WRITE(0xF7U, f7, sizeof(f7), 6U);
    ILI9341_INIT_WRITE(0xEAU, ea, sizeof(ea), 7U);
    ILI9341_INIT_WRITE(0xC0U, c0, sizeof(c0), 8U);
    ILI9341_INIT_WRITE(0xC1U, c1, sizeof(c1), 9U);
    ILI9341_INIT_WRITE(0xC5U, c5, sizeof(c5), 10U);
    ILI9341_INIT_WRITE(0xC7U, c7, sizeof(c7), 11U);
    ILI9341_INIT_WRITE(0x36U, memory_access, sizeof(memory_access), 12U);
    ILI9341_INIT_WRITE(0x3AU, pixel_format, sizeof(pixel_format), 13U);
    ILI9341_INIT_WRITE(0xB1U, b1, sizeof(b1), 14U);
    ILI9341_INIT_WRITE(0xB6U, b6, sizeof(b6), 15U);
    ILI9341_INIT_WRITE(0xF2U, f2, sizeof(f2), 16U);
    ILI9341_INIT_WRITE(0x26U, gamma_curve, sizeof(gamma_curve), 17U);
    ILI9341_INIT_WRITE(0xE0U, e0, sizeof(e0), 18U);
    ILI9341_INIT_WRITE(0xE1U, e1, sizeof(e1), 19U);
    ILI9341_INIT_WRITE(0x35U, b5, sizeof(b5), 20U);
    ILI9341_INIT_WRITE(0x2BU, row_window, sizeof(row_window), 21U);
    ILI9341_INIT_WRITE(0x2AU, column_window, sizeof(column_window), 22U);
    if (!write_command_only(transport, 0x11U)) {
        return false;
    }
#undef ILI9341_INIT_WRITE
    delay_ms(transport->context, 120U);
    g_u5_lcd_init_step = 23U;
    /* The FS-STM32U5 reference panel requires Display Inversion ON after
     * sleep-out.  It keeps the board's RGB565 deep UI palette from appearing
     * as a pale, inverted surface; MADCTL and the SPI pixel byte order remain
     * unchanged. */
    return write_command_only(transport, 0x21U) && write_command_only(transport, 0x29U) &&
           write_command_data(transport, 0x36U, memory_access, sizeof(memory_access)) &&
           write_command_data(transport, ILI9341_CMD_COLUMN_ADDRESS_SET, landscape_column_window,
                              sizeof(landscape_column_window)) &&
           write_command_data(transport, ILI9341_CMD_PAGE_ADDRESS_SET, landscape_row_window,
                              sizeof(landscape_row_window));
}

static bool write_window_data(companion_u5_ili9341_transport_t *transport, uint16_t start,
                              uint16_t end) {
    const uint8_t bytes[4] = {(uint8_t)(start >> 8U), (uint8_t)start, (uint8_t)(end >> 8U),
                              (uint8_t)end};

    return transport->set_data_mode(transport->context, true) &&
           transport->write_blocking(transport->context, bytes, sizeof(bytes));
}

void companion_u5_ili9341_transport_init(companion_u5_ili9341_transport_t *transport,
                                         companion_u5_ili9341_set_data_mode_fn set_data_mode,
                                         companion_u5_ili9341_write_blocking_fn write_blocking,
                                         companion_u5_ili9341_start_dma_fn start_dma,
                                         void *context) {
    if (transport != NULL) {
        transport->set_data_mode = set_data_mode;
        transport->write_blocking = write_blocking;
        transport->start_dma = start_dma;
        transport->context = context;
        atomic_init(&transport->transfer_active, false);
    }
}

bool companion_u5_ili9341_transport_start(companion_u5_ili9341_transport_t *transport,
                                          const companion_u5_display_area_t *area,
                                          const uint16_t *pixels, uint32_t byte_count) {
    if (transport == NULL || area == NULL || pixels == NULL || byte_count == 0U ||
        transport->set_data_mode == NULL || transport->write_blocking == NULL ||
        transport->start_dma == NULL ||
        atomic_load_explicit(&transport->transfer_active, memory_order_acquire) || area->x1 < 0 ||
        area->y1 < 0 || area->x2 < area->x1 || area->y2 < area->y1 ||
        area->x2 >= COMPANION_U5_DISPLAY_WIDTH || area->y2 >= COMPANION_U5_DISPLAY_HEIGHT) {
        return false;
    }
    if (!write_command(transport, ILI9341_CMD_COLUMN_ADDRESS_SET) ||
        !write_window_data(transport, (uint16_t)area->x1, (uint16_t)area->x2) ||
        !write_command(transport, ILI9341_CMD_PAGE_ADDRESS_SET) ||
        !write_window_data(transport, (uint16_t)area->y1, (uint16_t)area->y2) ||
        !write_command(transport, ILI9341_CMD_MEMORY_WRITE) ||
        !transport->set_data_mode(transport->context, true)) {
        return false;
    }
    atomic_store_explicit(&transport->transfer_active, true, memory_order_release);
    if (!transport->start_dma(transport->context, pixels, byte_count)) {
        atomic_store_explicit(&transport->transfer_active, false, memory_order_release);
        return false;
    }
    return true;
}

void companion_u5_ili9341_transport_complete(companion_u5_ili9341_transport_t *transport) {
    if (transport != NULL) {
        atomic_store_explicit(&transport->transfer_active, false, memory_order_release);
    }
}
