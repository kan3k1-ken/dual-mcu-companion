#include "u5_cota_boot_image.h"

#include "bootutil/image.h"
#include "storage/flash_map.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static uint8_t slot[512];
static const struct flash_area area = {.fa_size = sizeof(slot)};

int flash_area_read(const struct flash_area *input, uint32_t offset, void *bytes, uint32_t length) {
    if (input != &area || offset > sizeof(slot) || length > sizeof(slot) - offset) {
        return -1;
    }
    memcpy(bytes, slot + offset, length);
    return 0;
}

int bootutil_tlv_iter_begin(struct image_tlv_iter *it, const struct image_header *header,
                            const struct flash_area *input, uint16_t type, bool protected_only) {
    const uint32_t start = header->ih_hdr_size + header->ih_img_size;
    struct image_tlv_info protected_info;
    struct image_tlv_info regular_info;
    if (it == NULL || input != &area || !protected_only ||
        flash_area_read(input, start, &protected_info, sizeof(protected_info)) != 0 ||
        protected_info.it_magic != IMAGE_TLV_PROT_INFO_MAGIC ||
        protected_info.it_tlv_tot != header->ih_protect_tlv_size ||
        flash_area_read(input, start + protected_info.it_tlv_tot, &regular_info,
                        sizeof(regular_info)) != 0 ||
        regular_info.it_magic != IMAGE_TLV_INFO_MAGIC ||
        regular_info.it_tlv_tot < sizeof(regular_info)) {
        return -1;
    }
    *it = (struct image_tlv_iter){.hdr = header,
                                  .fap = input,
                                  .type = type,
                                  .prot = true,
                                  .prot_end = start + protected_info.it_tlv_tot,
                                  .tlv_off = start + sizeof(protected_info),
                                  .tlv_end = start + protected_info.it_tlv_tot +
                                             regular_info.it_tlv_tot};
    return 0;
}

int bootutil_tlv_iter_next(struct image_tlv_iter *it, uint32_t *offset, uint16_t *length,
                           uint16_t *type) {
    struct image_tlv tlv;
    if (it == NULL || offset == NULL || length == NULL || type == NULL ||
        it->tlv_off >= it->prot_end || it->prot_end - it->tlv_off < sizeof(tlv) ||
        flash_area_read(it->fap, it->tlv_off, &tlv, sizeof(tlv)) != 0 ||
        tlv.it_len > it->prot_end - it->tlv_off - sizeof(tlv)) {
        return -1;
    }
    *offset = it->tlv_off + sizeof(tlv);
    *length = tlv.it_len;
    *type = tlv.it_type;
    it->tlv_off = *offset + *length;
    return 0;
}

static void put16(uint8_t *bytes, uint16_t value) {
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8U);
}
static void put32(uint8_t *bytes, uint32_t value) {
    for (unsigned index = 0U; index < 4U; ++index) {
        bytes[index] = (uint8_t)(value >> (index * 8U));
    }
}
static struct image_header image(uint16_t protected_size) {
    return (struct image_header){.ih_magic = IMAGE_MAGIC,
                                 .ih_hdr_size = 32U,
                                 .ih_img_size = 64U,
                                 .ih_protect_tlv_size = protected_size};
}
static void prepare_counter(uint32_t counter, bool duplicate) {
    const uint32_t start = 96U;
    const uint16_t protected_bytes = duplicate ? 20U : 12U;
    memset(slot, 0xff, sizeof(slot));
    put16(slot + start, IMAGE_TLV_PROT_INFO_MAGIC);
    put16(slot + start + 2U, protected_bytes);
    put16(slot + start + 4U, IMAGE_TLV_SEC_CNT);
    put16(slot + start + 6U, 4U);
    put32(slot + start + 8U, counter);
    if (duplicate) {
        put16(slot + start + 12U, IMAGE_TLV_SEC_CNT);
        put16(slot + start + 14U, 4U);
        put32(slot + start + 16U, counter);
    }
    put16(slot + start + protected_bytes, IMAGE_TLV_INFO_MAGIC);
    put16(slot + start + protected_bytes + 2U, 4U);
}
int main(void) {
    struct image_header header;
    prepare_counter(7U, false);
    header = image(12U);
    assert(companion_u5_cota_boot_counter_matches(&header, &area, 7U, 112U));
    assert(!companion_u5_cota_boot_counter_matches(&header, &area, 7U, 111U));
    assert(!companion_u5_cota_boot_counter_matches(&header, &area, 8U, 112U));
    put16(slot + 100U, IMAGE_TLV_SHA256);
    assert(!companion_u5_cota_boot_counter_matches(&header, &area, 7U, 112U));
    prepare_counter(7U, true);
    header = image(20U);
    assert(!companion_u5_cota_boot_counter_matches(&header, &area, 7U, 120U));
    prepare_counter(7U, false);
    header = image(8U);
    assert(!companion_u5_cota_boot_counter_matches(&header, &area, 7U, 112U));
    struct image_header invalid = image(12U);
    invalid.ih_img_size = area.fa_size;
    assert(!companion_u5_cota_boot_counter_matches(&invalid, &area, 7U, 112U));
    puts("U5 COTA boot image: protected security counter and TLV bounds PASS");
    return 0;
}
