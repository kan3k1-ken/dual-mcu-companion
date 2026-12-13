#ifndef U5_COTA_PAIR_RECORD_TARGET_H
#define U5_COTA_PAIR_RECORD_TARGET_H

#include "u5_cota_pair_record.h"

/* Session-owner callback; reads only the two allocated pair pages and UID. */
bool companion_u5_cota_pair_record_target_read(void *context, u5_cota_pair_record_t *record);

/* Default-OFF maintenance API, no live transport. Revalidates native protection,
 * reviewed bootloader and UID independently of the caller's exact-request guard.
 * Writes only erased quadwords in the two allocated pair slots; never erases. */
u5_cota_pair_install_result_t
companion_u5_cota_pair_record_target_install(const u5_cota_pair_record_t *record,
                                             u5_cota_pair_install_guard_fn guard, void *context);

#endif
