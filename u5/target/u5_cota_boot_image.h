#ifndef COMPANION_U5_COTA_BOOT_IMAGE_H
#define COMPANION_U5_COTA_BOOT_IMAGE_H

#include <stdbool.h>
#include <stdint.h>

struct image_header;
struct flash_area;

/* Checks the exact protected counter and TLV bounds. Signature verification
 * remains mandatory; this function alone does not authenticate an image. */
bool companion_u5_cota_boot_counter_matches(const struct image_header *header,
                                            const struct flash_area *area,
                                            uint32_t admitted_counter,
                                            uint32_t admitted_image_bytes);

#endif
