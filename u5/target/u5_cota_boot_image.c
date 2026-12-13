#include "u5_cota_boot_image.h"

#include "bootutil/image.h"
#include "flash_map_backend/flash_map_backend.h"

#include <stddef.h>

bool companion_u5_cota_boot_counter_matches(const struct image_header *header,
                                            const struct flash_area *area,
                                            uint32_t admitted_counter,
                                            uint32_t admitted_image_bytes) {
    struct image_tlv_iter iterator;
    uint32_t protected_start;
    uint32_t protected_end;
    bool found = false;

    if (header == NULL || area == NULL || admitted_counter == 0U || admitted_image_bytes == 0U ||
        admitted_image_bytes > area->fa_size ||
        header->ih_magic != IMAGE_MAGIC || header->ih_hdr_size < sizeof(*header) ||
        header->ih_hdr_size > area->fa_size || header->ih_img_size == 0U ||
        header->ih_img_size > area->fa_size - header->ih_hdr_size) {
        return false;
    }
    protected_start = header->ih_hdr_size + header->ih_img_size;
    if (header->ih_protect_tlv_size < sizeof(struct image_tlv_info) ||
        header->ih_protect_tlv_size > area->fa_size - protected_start) {
        return false;
    }
    protected_end = protected_start + header->ih_protect_tlv_size;
    if (area->fa_size - protected_end < sizeof(struct image_tlv_info) ||
        bootutil_tlv_iter_begin(&iterator, header, area, IMAGE_TLV_ANY, true) != 0 ||
        iterator.prot_end != protected_end || iterator.tlv_end != admitted_image_bytes ||
        iterator.tlv_end > area->fa_size ||
        iterator.tlv_end < protected_end + sizeof(struct image_tlv_info)) {
        return false;
    }
    while (iterator.tlv_off < protected_end) {
        uint32_t offset;
        uint16_t length, type;
        uint8_t bytes[4];
        if (protected_end - iterator.tlv_off < sizeof(struct image_tlv) ||
            bootutil_tlv_iter_next(&iterator, &offset, &length, &type) != 0 ||
            offset > protected_end || length > protected_end - offset) {
            return false;
        }
        if (type != IMAGE_TLV_SEC_CNT) {
            continue;
        }
        if (found || length != sizeof(bytes) ||
            flash_area_read(area, offset, bytes, sizeof(bytes)) != 0) {
            return false;
        }
        const uint32_t counter = (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8U) |
                                 ((uint32_t)bytes[2] << 16U) | ((uint32_t)bytes[3] << 24U);
        if (counter != admitted_counter) {
            return false;
        }
        found = true;
    }
    return found;
}
