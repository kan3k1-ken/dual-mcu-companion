#include "bootutil/security_cnt.h"
#include "u5_ota_rollback_counter.h"
#include "u5_ota_rollback_counter_target.h"

#include <stddef.h>

#define COMPANION_U5_OTA_IMAGE_ID 0U

static bool load_counter(companion_u5_ota_rollback_counter_t *counter) {
    return companion_u5_ota_rollback_counter_load(companion_u5_ota_rollback_target_storage(),
                                                  counter);
}

fih_ret boot_nv_security_counter_init(void) {
    companion_u5_ota_rollback_counter_t counter;
    FIH_RET(load_counter(&counter) ? FIH_SUCCESS : FIH_FAILURE);
}

fih_ret boot_nv_security_counter_get(uint32_t image_id, fih_int *security_cnt) {
    companion_u5_ota_rollback_counter_t counter;
    if (image_id != COMPANION_U5_OTA_IMAGE_ID || security_cnt == NULL || !load_counter(&counter)) {
        FIH_RET(FIH_FAILURE);
    }
    *security_cnt = fih_int_encode((int)counter.counter);
    FIH_RET(FIH_SUCCESS);
}

int32_t boot_nv_security_counter_update(uint32_t image_id, uint32_t img_security_cnt) {
    companion_u5_ota_rollback_counter_t counter;
    if (image_id != COMPANION_U5_OTA_IMAGE_ID ||
        !companion_u5_ota_rollback_counter_update(companion_u5_ota_rollback_target_storage(),
                                                  img_security_cnt, &counter)) {
        return -1;
    }
    return 0;
}

fih_ret boot_nv_security_counter_is_update_possible(uint32_t image_id,
                                                    uint32_t img_security_cnt) {
    companion_u5_ota_rollback_counter_t counter;
    if (image_id != COMPANION_U5_OTA_IMAGE_ID || !load_counter(&counter) ||
        !companion_u5_ota_rollback_counter_accepts(&counter, img_security_cnt)) {
        FIH_RET(FIH_FAILURE);
    }
    FIH_RET(FIH_SUCCESS);
}
