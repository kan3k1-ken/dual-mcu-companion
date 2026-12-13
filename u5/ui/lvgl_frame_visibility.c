#include "lvgl_frame_visibility.h"

#include "lvgl_face_view_model.h"

#include <stddef.h>
#include <string.h>

static bool visibility_menu_window(companion_u5_lvgl_menu_item_t selected,
                                   companion_u5_lvgl_menu_item_t *previous,
                                   companion_u5_lvgl_menu_item_t *current,
                                   companion_u5_lvgl_menu_item_t *next) {
    int previous_value;
    int next_value;
    if ((unsigned)selected >= (unsigned)COMPANION_U5_LVGL_MENU_COUNT || previous == NULL ||
        current == NULL || next == NULL)
        return false;
    previous_value = (int)selected - 1;
    next_value = (int)selected + 1;
    if (previous_value < 0)
        previous_value += (int)COMPANION_U5_LVGL_MENU_COUNT;
    if (next_value >= (int)COMPANION_U5_LVGL_MENU_COUNT)
        next_value -= (int)COMPANION_U5_LVGL_MENU_COUNT;
    *previous = (companion_u5_lvgl_menu_item_t)previous_value;
    *current = selected;
    *next = (companion_u5_lvgl_menu_item_t)next_value;
    return *previous != *current && *current != *next && *previous != *next;
}

static bool text_equal(const char *left, const char *right, size_t capacity) {
    if (left == NULL || right == NULL)
        return left == right;
    return strncmp(left, right, capacity) == 0;
}

static bool same_face_status(const companion_u5_lvgl_frame_t *left,
                             const companion_u5_lvgl_frame_t *right) {
    if (left->safety_state != right->safety_state ||
        left->s3_network_available != right->s3_network_available ||
        left->environment_sample_valid != right->environment_sample_valid ||
        left->battery_valid != right->battery_valid)
        return false;
    if (left->environment_sample_valid && left->temperature_centi_c != right->temperature_centi_c)
        return false;
    if (left->battery_valid && left->battery_per_mille != right->battery_per_mille)
        return false;
    return true;
}

static bool same_face_pose(const companion_u5_lvgl_frame_t *left,
                           const companion_u5_lvgl_frame_t *right) {
    return left->emotion_valid == right->emotion_valid &&
           (!left->emotion_valid || (left->emotion_valence == right->emotion_valence &&
                                     left->emotion_confidence == right->emotion_confidence)) &&
           left->assistant_emotion_valid == right->assistant_emotion_valid &&
           (!left->assistant_emotion_valid || left->assistant_emotion == right->assistant_emotion);
}

static bool same_menu_card_metadata(const companion_u5_lvgl_frame_t *left,
                                    const companion_u5_lvgl_frame_t *right,
                                    companion_u5_lvgl_menu_item_t item) {
    if (left == NULL || right == NULL)
        return false;
    /* Keep this projection aligned with menu_render(): only the subtitle for a
     * materialized card can affect the current display region. */
    switch (item) {
    case COMPANION_U5_LVGL_MENU_STATUS:
        return left->environment_sample_valid == right->environment_sample_valid;
    case COMPANION_U5_LVGL_MENU_DEVICE:
        return left->device_status == right->device_status;
    case COMPANION_U5_LVGL_MENU_NETWORK:
        return left->s3_network_available == right->s3_network_available &&
               left->esp12f_network_available == right->esp12f_network_available;
    case COMPANION_U5_LVGL_MENU_PRIVACY:
        return left->privacy_attention_required == right->privacy_attention_required;
    case COMPANION_U5_LVGL_MENU_CONTROL:
        return left->console_authorized == right->console_authorized;
    case COMPANION_U5_LVGL_MENU_GAMES:
        return true;
    case COMPANION_U5_LVGL_MENU_SETTINGS:
        return left->language == right->language;
    default:
        return false;
    }
}

static bool same_visible_menu_metadata(const companion_u5_lvgl_frame_t *left,
                                       const companion_u5_lvgl_frame_t *right) {
    companion_u5_lvgl_menu_item_t previous;
    companion_u5_lvgl_menu_item_t current;
    companion_u5_lvgl_menu_item_t next;
    const companion_u5_lvgl_menu_item_t *items[] = {&previous, &current, &next};
    if (left == NULL || right == NULL ||
        !visibility_menu_window(right->menu_item, &previous, &current, &next))
        return false;
    for (unsigned slot = 0U; slot < 3U; slot++) {
        if (!same_menu_card_metadata(left, right, *items[slot]))
            return false;
    }
    return true;
}

static bool same_detail_content(const companion_u5_lvgl_frame_t *left,
                                const companion_u5_lvgl_frame_t *right) {
    if (left->menu_item != right->menu_item)
        return false;
    switch (right->menu_item) {
    case COMPANION_U5_LVGL_MENU_STATUS:
        return left->environment_sample_valid == right->environment_sample_valid &&
               left->environment_freshness == right->environment_freshness &&
               (!right->environment_sample_valid ||
                (left->temperature_centi_c == right->temperature_centi_c &&
                 left->humidity_centipercent == right->humidity_centipercent)) &&
               left->tof_valid == right->tof_valid && left->tof_freshness == right->tof_freshness &&
               (!right->tof_valid || left->tof_distance_mm == right->tof_distance_mm) &&
               left->imu_valid == right->imu_valid && left->imu_freshness == right->imu_freshness &&
               (!right->imu_valid || left->imu_stable == right->imu_stable);
    case COMPANION_U5_LVGL_MENU_DEVICE:
        return text_equal(left->device_text, right->device_text,
                          COMPANION_U5_LVGL_DEVICE_TEXT_SIZE) &&
               left->device_status == right->device_status && left->imu_valid == right->imu_valid &&
               left->imu_stable == right->imu_stable && left->tof_valid == right->tof_valid &&
               left->imu_freshness == right->imu_freshness &&
               left->tof_freshness == right->tof_freshness;
    case COMPANION_U5_LVGL_MENU_NETWORK:
        return left->s3_network_available == right->s3_network_available &&
               left->esp12f_network_available == right->esp12f_network_available &&
               left->s3_uart_state == right->s3_uart_state;
    case COMPANION_U5_LVGL_MENU_PRIVACY:
        return text_equal(left->camera_privacy_text, right->camera_privacy_text,
                          COMPANION_U5_LVGL_PRIVACY_TEXT_SIZE) &&
               text_equal(left->microphone_privacy_text, right->microphone_privacy_text,
                          COMPANION_U5_LVGL_PRIVACY_TEXT_SIZE) &&
               left->privacy_attention_required == right->privacy_attention_required &&
               left->console_authorized == right->console_authorized;
    case COMPANION_U5_LVGL_MENU_CONTROL:
        return left->console_authorized == right->console_authorized &&
               text_equal(left->action_text, right->action_text,
                          COMPANION_U5_LVGL_ACTION_TEXT_SIZE) &&
               text_equal(left->safety_text, right->safety_text,
                          COMPANION_U5_LVGL_SAFETY_TEXT_SIZE) &&
               left->pending_request == right->pending_request;
    case COMPANION_U5_LVGL_MENU_SETTINGS:
        return left->language == right->language;
    case COMPANION_U5_LVGL_MENU_GAMES:
        return true;
    default:
        return false;
    }
}

uint8_t companion_u5_lvgl_frame_dirty(const companion_u5_lvgl_frame_t *previous,
                                      const companion_u5_lvgl_frame_t *next) {
    uint8_t dirty = COMPANION_U5_LVGL_DIRTY_NONE;

    if (next == NULL || !next->valid || previous == NULL || !previous->valid)
        return COMPANION_U5_LVGL_DIRTY_FULL;
    if (previous->page != next->page || previous->mode != next->mode)
        return COMPANION_U5_LVGL_DIRTY_FULL;

    switch (next->page) {
    case COMPANION_U5_LVGL_PAGE_FACE:
        if (!same_face_status(previous, next))
            dirty |= COMPANION_U5_LVGL_DIRTY_STATUS_RAIL;
        if (!same_face_pose(previous, next))
            dirty |= COMPANION_U5_LVGL_DIRTY_FACE;
        break;
    case COMPANION_U5_LVGL_PAGE_MENU:
        /* The menu is a fixed three-card viewport.  A selection change only
         * replaces the old and new viewport windows; page changes above still
         * require a complete frame. */
        if ((unsigned)next->menu_item >= (unsigned)COMPANION_U5_LVGL_MENU_COUNT)
            return COMPANION_U5_LVGL_DIRTY_FULL;
        if (previous->menu_item != next->menu_item || !same_visible_menu_metadata(previous, next))
            dirty = COMPANION_U5_LVGL_DIRTY_MENU;
        break;
    case COMPANION_U5_LVGL_PAGE_PIN:
        if (previous->pin_length != next->pin_length ||
            previous->pin_feedback != next->pin_feedback)
            dirty = COMPANION_U5_LVGL_DIRTY_FULL;
        break;
    case COMPANION_U5_LVGL_PAGE_DETAIL:
        if (previous->menu_item != next->menu_item)
            dirty = COMPANION_U5_LVGL_DIRTY_FULL;
        else if (!same_detail_content(previous, next))
            dirty = COMPANION_U5_LVGL_DIRTY_DETAIL;
        break;
    case COMPANION_U5_LVGL_PAGE_GAME_MENU:
        break;
    case COMPANION_U5_LVGL_PAGE_GAME:
        if (previous->game != next->game)
            dirty = COMPANION_U5_LVGL_DIRTY_GAME;
        break;
    default:
        dirty = COMPANION_U5_LVGL_DIRTY_FULL;
        break;
    }
    return dirty;
}
