#include "lvgl_ui.h"

#define LOCAL_PIN_TIMEOUT_MS 5000U

static void clear_pin_session(companion_u5_lvgl_ui_t *ui) {
    volatile char *pin = ui->pin_request.pin;
    for (size_t index = 0U; index < sizeof(ui->pin_request.pin); ++index) {
        pin[index] = '\0';
    }
    ui->pin_request.sequence = 0U;
    ui->pin_request_pending = false;
    ui->pin_authenticated = false;
}

static const companion_u5_lvgl_menu_item_t active_menu[] = {
    COMPANION_U5_LVGL_MENU_STATUS,   COMPANION_U5_LVGL_MENU_DEVICE,  COMPANION_U5_LVGL_MENU_NETWORK,
    COMPANION_U5_LVGL_MENU_PRIVACY,  COMPANION_U5_LVGL_MENU_CONTROL, COMPANION_U5_LVGL_MENU_GAMES,
    COMPANION_U5_LVGL_MENU_SETTINGS,
};

static int active_menu_index(companion_u5_lvgl_menu_item_t item) {
    for (unsigned i = 0U; i < sizeof(active_menu) / sizeof(active_menu[0]); i++) {
        if (active_menu[i] == item)
            return (int)i;
    }
    return -1;
}

companion_u5_lvgl_menu_item_t companion_u5_lvgl_menu_step(companion_u5_lvgl_menu_item_t item,
                                                          int8_t delta) {
    int step;
    int direction;
    unsigned remaining;
    const int count = (int)(sizeof(active_menu) / sizeof(active_menu[0]));
    step = active_menu_index(item);
    if (step < 0)
        return COMPANION_U5_LVGL_MENU_STATUS;
    direction = delta < 0 ? -1 : 1;
    remaining = (unsigned)(delta < 0 ? -(int)delta : (int)delta);
    while (remaining-- > 0U) {
        step += direction;
        if (step < 0)
            step = count - 1;
        else if (step >= count)
            step = 0;
    }
    return active_menu[step];
}

int8_t companion_u5_lvgl_menu_relative_position(companion_u5_lvgl_menu_item_t item,
                                                companion_u5_lvgl_menu_item_t selected) {
    int relative;
    const int item_index = active_menu_index(item);
    const int selected_index = active_menu_index(selected);
    const int count = (int)(sizeof(active_menu) / sizeof(active_menu[0]));
    if (item_index < 0 || selected_index < 0)
        return INT8_MAX;
    relative = item_index - selected_index;
    if (relative > count / 2)
        relative -= count;
    else if (relative < -(count / 2))
        relative += count;
    return (int8_t)relative;
}

bool companion_u5_lvgl_menu_window(companion_u5_lvgl_menu_item_t selected,
                                   companion_u5_lvgl_menu_item_t *previous,
                                   companion_u5_lvgl_menu_item_t *current,
                                   companion_u5_lvgl_menu_item_t *next) {
    if (active_menu_index(selected) < 0 || previous == NULL || current == NULL || next == NULL) {
        return false;
    }
    *current = selected;
    *previous = companion_u5_lvgl_menu_step(selected, -1);
    *next = companion_u5_lvgl_menu_step(selected, 1);
    return *previous != *current && *current != *next && *previous != *next;
}

companion_u5_lvgl_touch_event_t
companion_u5_lvgl_menu_activation_event(companion_u5_lvgl_menu_item_t item) {
    if ((unsigned)item >= (unsigned)COMPANION_U5_LVGL_MENU_COUNT) {
        return COMPANION_U5_LVGL_TOUCH_NONE;
    }
    return (
        companion_u5_lvgl_touch_event_t)((unsigned)COMPANION_U5_LVGL_TOUCH_MENU_ACTIVATE_STATUS +
                                         (unsigned)item);
}

bool companion_u5_lvgl_menu_item_from_activation_event(companion_u5_lvgl_touch_event_t event,
                                                       companion_u5_lvgl_menu_item_t *item) {
    const unsigned first = (unsigned)COMPANION_U5_LVGL_TOUCH_MENU_ACTIVATE_STATUS;
    const unsigned value = (unsigned)event;
    if (item == NULL || value < first || value >= first + (unsigned)COMPANION_U5_LVGL_MENU_COUNT) {
        return false;
    }
    *item = (companion_u5_lvgl_menu_item_t)(value - first);
    return true;
}

bool companion_u5_lvgl_ui_resolve_touch_event(bool gesture_event_is_new,
                                              companion_u5_lvgl_touch_event_t gesture_event,
                                              companion_u5_lvgl_touch_event_t view_event,
                                              companion_u5_lvgl_touch_event_t *resolved_event) {
    if (resolved_event == NULL) {
        return false;
    }
    *resolved_event = COMPANION_U5_LVGL_TOUCH_NONE;
    if (gesture_event_is_new ||
        (unsigned)gesture_event >= (unsigned)COMPANION_U5_LVGL_TOUCH_COUNT ||
        (unsigned)view_event >= (unsigned)COMPANION_U5_LVGL_TOUCH_COUNT) {
        return false;
    }
    *resolved_event = view_event != COMPANION_U5_LVGL_TOUCH_NONE ? view_event : gesture_event;
    return *resolved_event != COMPANION_U5_LVGL_TOUCH_NONE;
}

static bool copy_literal(char *destination, size_t capacity, const char *value) {
    size_t index = 0U;
    if (destination == NULL || value == NULL || capacity == 0U)
        return false;
    while (value[index] != '\0') {
        if (index + 1U >= capacity)
            return false;
        destination[index] = value[index];
        index++;
    }
    destination[index] = '\0';
    return true;
}

static bool copy_enum(char *destination, size_t capacity, const char *prefix, unsigned value) {
    char digits[10];
    size_t prefix_length = 0U;
    size_t digit_count = 0U;
    size_t index;
    if (destination == NULL || prefix == NULL || capacity == 0U)
        return false;
    while (prefix[prefix_length] != '\0')
        prefix_length++;
    do {
        digits[digit_count++] = (char)('0' + (value % 10U));
        value /= 10U;
    } while (value != 0U && digit_count < sizeof(digits));
    if (value != 0U || prefix_length + digit_count + 1U > capacity)
        return false;
    for (index = 0U; index < prefix_length; index++)
        destination[index] = prefix[index];
    for (index = 0U; index < digit_count; index++)
        destination[prefix_length + index] = digits[digit_count - index - 1U];
    destination[prefix_length + digit_count] = '\0';
    return true;
}

static bool render_privacy(char *destination, size_t capacity,
                           companion_physical_resource_state_t state) {
    const char *text = "UNKNOWN";
    if (state == COMPANION_PHYSICAL_RESOURCE_DISABLED)
        text = "DISABLED";
    else if (state == COMPANION_PHYSICAL_RESOURCE_ENABLED)
        text = "ENABLED";
    else if (state != COMPANION_PHYSICAL_RESOURCE_UNKNOWN)
        return false;
    return copy_literal(destination, capacity, text);
}

static bool valid_freshness(companion_u5_lvgl_fact_freshness_t freshness) {
    return (unsigned)freshness < (unsigned)COMPANION_U5_LVGL_FACT_COUNT;
}

static bool valid_page(companion_u5_lvgl_page_t page) {
    return (unsigned)page < (unsigned)COMPANION_U5_LVGL_PAGE_COUNT;
}

static bool valid_menu_item(companion_u5_lvgl_menu_item_t item) {
    return (unsigned)item < (unsigned)COMPANION_U5_LVGL_MENU_COUNT;
}

static bool valid_game(companion_u5_lvgl_game_t game) {
    return game == COMPANION_U5_LVGL_GAME_SNAKE;
}

static bool valid_language(companion_u5_lvgl_language_t language) {
    return (unsigned)language < (unsigned)COMPANION_U5_LVGL_LANGUAGE_COUNT;
}

static bool valid_pin_feedback(companion_u5_lvgl_pin_feedback_t feedback) {
    return (unsigned)feedback < (unsigned)COMPANION_U5_LVGL_PIN_FEEDBACK_COUNT;
}

static bool render_fact(char *destination, size_t capacity,
                        companion_u5_lvgl_fact_freshness_t freshness, const char *current_text) {
    if (freshness == COMPANION_U5_LVGL_FACT_CURRENT)
        return copy_literal(destination, capacity, current_text);
    return copy_literal(destination, capacity,
                        freshness == COMPANION_U5_LVGL_FACT_STALE ? "STALE" : "UNKNOWN");
}

static companion_u5_lvgl_fact_freshness_t sensor_freshness(bool valid, bool sample_seen) {
    if (valid)
        return COMPANION_U5_LVGL_FACT_CURRENT;
    return sample_seen ? COMPANION_U5_LVGL_FACT_STALE : COMPANION_U5_LVGL_FACT_UNKNOWN;
}

static const char *const environment_labels[COMPANION_ENVIRONMENT_CONDITION_COUNT] = {
    [COMPANION_ENVIRONMENT_CONDITION_NONE] = "NORMAL",
    [COMPANION_ENVIRONMENT_CONDITION_TEMPERATURE_LOW] = "TEMPERATURE LOW",
    [COMPANION_ENVIRONMENT_CONDITION_TEMPERATURE_HIGH] = "TEMPERATURE HIGH",
    [COMPANION_ENVIRONMENT_CONDITION_HUMIDITY_LOW] = "HUMIDITY LOW",
    [COMPANION_ENVIRONMENT_CONDITION_HUMIDITY_HIGH] = "HUMIDITY HIGH",
};

static const char *const device_labels[COMPANION_U5_DEVICE_STATUS_COUNT] = {
    [COMPANION_U5_DEVICE_STATUS_UNKNOWN] = "UNKNOWN",
    [COMPANION_U5_DEVICE_STATUS_NOMINAL] = "NOMINAL",
    [COMPANION_U5_DEVICE_STATUS_ATTENTION] = "ATTENTION",
    [COMPANION_U5_DEVICE_STATUS_EMERGENCY] = "EMERGENCY",
};

static bool render_status(companion_u5_lvgl_frame_t *frame) {
    const char *profile_text;
    if (frame == NULL)
        return false;
    if (!render_fact(frame->status_environment_text, sizeof(frame->status_environment_text),
                     frame->environment_freshness,
                     environment_labels[frame->environment_condition]) ||
        !render_fact(frame->status_device_text, sizeof(frame->status_device_text),
                     frame->device_freshness, device_labels[frame->device_status]))
        return false;
    if (frame->privacy_attention_required)
        profile_text = "WITHHELD";
    else if (frame->profile_relationship_freshness == COMPANION_U5_LVGL_FACT_STALE)
        profile_text = "STALE";
    else if (frame->profile_relationship_freshness == COMPANION_U5_LVGL_FACT_UNKNOWN ||
             frame->profile_relationship == COMPANION_U5_LVGL_PROFILE_UNKNOWN)
        profile_text = "UNKNOWN";
    else if (frame->profile_relationship == COMPANION_U5_LVGL_PROFILE_RECOGNIZED)
        profile_text = "PROFILE_RECOGNIZED";
    else if (frame->profile_relationship == COMPANION_U5_LVGL_PROFILE_UNRECOGNIZED)
        profile_text = "PROFILE_UNRECOGNIZED";
    else
        profile_text = "PROFILE_ATTENTION";
    return copy_literal(frame->status_profile_text, sizeof(frame->status_profile_text),
                        profile_text);
}

static void clear_frame(companion_u5_lvgl_frame_t *frame) {
    if (frame == NULL)
        return;
    *frame = (companion_u5_lvgl_frame_t){0};
    frame->mode = COMPANION_U5_LVGL_MODE_NORMAL;
    frame->page = COMPANION_U5_LVGL_PAGE_FACE;
    frame->menu_item = COMPANION_U5_LVGL_MENU_STATUS;
    frame->game = COMPANION_U5_LVGL_GAME_NONE;
    frame->language = COMPANION_U5_LVGL_LANGUAGE_ENGLISH;
    frame->pin_length = 0U;
    (void)copy_literal(frame->safety_text, sizeof(frame->safety_text), "UNKNOWN");
    (void)copy_literal(frame->environment_text, sizeof(frame->environment_text), "UNKNOWN");
    (void)copy_literal(frame->device_text, sizeof(frame->device_text), "UNKNOWN");
    (void)copy_literal(frame->network_text, sizeof(frame->network_text), "OFFLINE");
    (void)copy_literal(frame->s3_network_text, sizeof(frame->s3_network_text), "OFFLINE");
    (void)copy_literal(frame->esp12f_network_text, sizeof(frame->esp12f_network_text), "OFFLINE");
    (void)copy_literal(frame->camera_privacy_text, sizeof(frame->camera_privacy_text), "UNKNOWN");
    (void)copy_literal(frame->microphone_privacy_text, sizeof(frame->microphone_privacy_text),
                       "UNKNOWN");
    (void)copy_literal(frame->action_text, sizeof(frame->action_text), "UNAVAILABLE");
    frame->environment_freshness = COMPANION_U5_LVGL_FACT_UNKNOWN;
    frame->profile_relationship_freshness = COMPANION_U5_LVGL_FACT_UNKNOWN;
    frame->device_freshness = COMPANION_U5_LVGL_FACT_UNKNOWN;
    frame->profile_relationship = COMPANION_U5_LVGL_PROFILE_UNKNOWN;
    (void)render_status(frame);
}

static bool valid_normal(const companion_u5_ui_normal_state_t *normal) {
    bool camera_available;
    bool microphone_available;
    if (normal == NULL || !normal->valid || normal->safety_state < COMPANION_SAFETY_SAFE_IDLE ||
        normal->safety_state > COMPANION_SAFETY_EMERGENCY_STOP ||
        normal->camera_privacy_state < COMPANION_PHYSICAL_RESOURCE_UNKNOWN ||
        normal->camera_privacy_state > COMPANION_PHYSICAL_RESOURCE_ENABLED ||
        normal->microphone_privacy_state < COMPANION_PHYSICAL_RESOURCE_UNKNOWN ||
        normal->microphone_privacy_state > COMPANION_PHYSICAL_RESOURCE_ENABLED ||
        normal->environment_condition < COMPANION_ENVIRONMENT_CONDITION_NONE ||
        normal->environment_condition >= (unsigned)COMPANION_ENVIRONMENT_CONDITION_COUNT)
        return false;
    camera_available = normal->camera_privacy_state == COMPANION_PHYSICAL_RESOURCE_ENABLED;
    microphone_available = normal->microphone_privacy_state == COMPANION_PHYSICAL_RESOURCE_ENABLED;
    return normal->network_available ==
               (normal->s3_network_available || normal->esp12f_network_available) &&
           normal->camera_available == camera_available &&
           normal->microphone_available == microphone_available &&
           normal->privacy_attention_required == (!camera_available || !microphone_available);
}

static bool valid_device(const companion_u5_device_status_result_t *device) {
    return device != NULL && device->valid &&
           (unsigned)device->status > (unsigned)COMPANION_U5_DEVICE_STATUS_UNKNOWN &&
           (unsigned)device->status < (unsigned)COMPANION_U5_DEVICE_STATUS_COUNT &&
           (unsigned)device->network < (unsigned)COMPANION_U5_NETWORK_COUNT;
}

static bool coherent(const companion_u5_ui_normal_state_t *normal,
                     const companion_u5_device_status_result_t *device) {
    bool network = device->network != COMPANION_U5_NETWORK_NONE;
    if (normal->network_available != network ||
        normal->camera_available != device->camera_available ||
        normal->microphone_available != device->microphone_available)
        return false;
    if (normal->safety_state == COMPANION_SAFETY_EMERGENCY_STOP)
        return device->status == COMPANION_U5_DEVICE_STATUS_EMERGENCY;
    if (normal->safety_state != COMPANION_SAFETY_ACTIVE)
        return device->status != COMPANION_U5_DEVICE_STATUS_NOMINAL;
    return device->status != COMPANION_U5_DEVICE_STATUS_EMERGENCY;
}

static bool action_allowed(const companion_u5_lvgl_frame_t *frame, bool administrator_authorized) {
    return frame != NULL && frame->valid && administrator_authorized &&
           frame->mode == COMPANION_U5_LVGL_MODE_ADMIN_CONSOLE &&
           frame->safety_state == COMPANION_SAFETY_ACTIVE && !frame->privacy_attention_required;
}

static void clear_pending_action(companion_u5_lvgl_frame_t *frame) {
    if (frame == NULL)
        return;
    frame->pending_request = COMPANION_U5_LVGL_REQUEST_NONE;
    frame->request_result = COMPANION_U5_LVGL_REQUEST_RESULT_NONE;
    frame->confirmation_pending = COMPANION_U5_LVGL_CONFIRMATION_NONE;
    frame->confirmation_required = false;
    frame->request_physically_confirmed = false;
}

static void clear_pin_input(companion_u5_lvgl_frame_t *frame) {
    if (frame == NULL)
        return;
    frame->pin_length = 0U;
    for (unsigned index = 0U; index < sizeof(frame->pin_digits); index++)
        frame->pin_digits[index] = '\0';
}

static bool render_action_text(companion_u5_lvgl_frame_t *frame) {
    const char *text = "READ_ONLY";
    if (frame == NULL)
        return false;
    if (frame->confirmation_pending == COMPANION_U5_LVGL_CONFIRMATION_PROFILE_DELETE)
        text = "CONFIRM_PROFILE_DELETE";
    else if (frame->confirmation_pending == COMPANION_U5_LVGL_CONFIRMATION_RECOVERY)
        text = "CONFIRM_RECOVERY";
    else if (frame->pending_request != COMPANION_U5_LVGL_REQUEST_NONE &&
             frame->confirmation_required)
        text = "PRESS_PC9";
    else if (frame->pending_request != COMPANION_U5_LVGL_REQUEST_NONE)
        text = "REQUEST_QUEUED";
    else if (frame->request_result == COMPANION_U5_LVGL_REQUEST_RESULT_QUEUED)
        text = "QUEUED";
    else if (frame->request_result == COMPANION_U5_LVGL_REQUEST_RESULT_UNAVAILABLE)
        text = "UNAVAILABLE";
    else if (frame->request_result == COMPANION_U5_LVGL_REQUEST_RESULT_BUSY)
        text = "BUSY";
    else if (frame->request_result == COMPANION_U5_LVGL_REQUEST_RESULT_FAILED)
        text = "FAILED";
    else if (frame->configuration_action_available)
        text = "CONFIGURE";
    return copy_literal(frame->action_text, sizeof(frame->action_text), text);
}

static bool set_request(companion_u5_lvgl_frame_t *frame, companion_u5_lvgl_request_t request,
                        bool administrator_authorized) {
    if (!action_allowed(frame, administrator_authorized) ||
        frame->pending_request != COMPANION_U5_LVGL_REQUEST_NONE ||
        request <= COMPANION_U5_LVGL_REQUEST_NONE || request >= COMPANION_U5_LVGL_REQUEST_COUNT)
        return false;
    frame->pending_request = request;
    frame->request_result = COMPANION_U5_LVGL_REQUEST_RESULT_NONE;
    frame->confirmation_pending = COMPANION_U5_LVGL_CONFIRMATION_NONE;
    frame->confirmation_required = true;
    frame->request_physically_confirmed = false;
    return render_action_text(frame);
}

static bool request_confirmation(companion_u5_lvgl_frame_t *frame,
                                 companion_u5_lvgl_confirmation_t confirmation,
                                 bool administrator_authorized) {
    if (!action_allowed(frame, administrator_authorized) ||
        frame->pending_request != COMPANION_U5_LVGL_REQUEST_NONE ||
        confirmation <= COMPANION_U5_LVGL_CONFIRMATION_NONE ||
        confirmation >= COMPANION_U5_LVGL_CONFIRMATION_COUNT)
        return false;
    frame->pending_request = COMPANION_U5_LVGL_REQUEST_NONE;
    frame->request_physically_confirmed = false;
    frame->confirmation_pending = confirmation;
    frame->confirmation_required = true;
    return render_action_text(frame);
}

static bool confirm_request(companion_u5_lvgl_frame_t *frame,
                            companion_u5_lvgl_confirmation_t expected,
                            companion_u5_lvgl_request_t request, bool administrator_authorized) {
    if (!action_allowed(frame, administrator_authorized) || frame->confirmation_pending != expected)
        return false;
    return set_request(frame, request, administrator_authorized);
}

void companion_u5_lvgl_ui_init(companion_u5_lvgl_ui_t *ui) {
    if (ui != NULL) {
        *ui = (companion_u5_lvgl_ui_t){0};
        clear_frame(&ui->frame);
    }
}

void companion_u5_lvgl_ui_bootstrap(companion_u5_lvgl_ui_t *ui) {
    if (ui == NULL)
        return;
    clear_pin_session(ui);
    clear_frame(&ui->frame);
    ui->frame.valid = true;
    ui->frame.mode = COMPANION_U5_LVGL_MODE_NORMAL;
    ui->frame.safety_state = COMPANION_SAFETY_SAFE_IDLE;
    ui->frame.camera_privacy_state = COMPANION_PHYSICAL_RESOURCE_UNKNOWN;
    ui->frame.microphone_privacy_state = COMPANION_PHYSICAL_RESOURCE_UNKNOWN;
    ui->frame.network = COMPANION_U5_NETWORK_NONE;
    ui->frame.privacy_attention_required = true;
    ui->frame.s3_network_available = false;
    ui->frame.esp12f_network_available = false;
    ui->frame.console_authorized = false;
    ui->frame.configuration_action_available = false;
    ui->frame.profile_edit_action_available = false;
    ui->frame.profile_delete_action_available = false;
    ui->frame.recovery_action_available = false;
    ui->frame.settings_action_available = false;
    ui->frame.diagnostic_export_action_available = false;
    (void)copy_literal(ui->frame.safety_text, sizeof(ui->frame.safety_text), "SAFE_IDLE");
    (void)copy_literal(ui->frame.environment_text, sizeof(ui->frame.environment_text), "WAIT");
    (void)copy_literal(ui->frame.device_text, sizeof(ui->frame.device_text), "STARTING");
    (void)copy_literal(ui->frame.network_text, sizeof(ui->frame.network_text), "UNKNOWN");
    (void)copy_literal(ui->frame.s3_network_text, sizeof(ui->frame.s3_network_text), "UNKNOWN");
    (void)copy_literal(ui->frame.esp12f_network_text, sizeof(ui->frame.esp12f_network_text),
                       "UNKNOWN");
    (void)copy_literal(ui->frame.camera_privacy_text, sizeof(ui->frame.camera_privacy_text),
                       "UNKNOWN");
    (void)copy_literal(ui->frame.microphone_privacy_text, sizeof(ui->frame.microphone_privacy_text),
                       "UNKNOWN");
    (void)render_action_text(&ui->frame);
    (void)render_status(&ui->frame);
}

bool companion_u5_lvgl_ui_update(companion_u5_lvgl_ui_t *ui,
                                 const companion_u5_ui_normal_state_t *normal,
                                 const companion_u5_device_status_result_t *device,
                                 bool administrator_authorized) {
    companion_u5_lvgl_frame_t next;
    if (ui == NULL || !valid_normal(normal) || !valid_device(device) || !coherent(normal, device)) {
        if (ui != NULL) {
            clear_pin_session(ui);
            clear_frame(&ui->frame);
        }
        return false;
    }
    next = (companion_u5_lvgl_frame_t){0};
    next.valid = true;
    if (ui->frame.mode == COMPANION_U5_LVGL_MODE_STATUS)
        next.mode = COMPANION_U5_LVGL_MODE_STATUS;
    else if (administrator_authorized && ui->frame.mode == COMPANION_U5_LVGL_MODE_ADMIN_CONSOLE)
        next.mode = COMPANION_U5_LVGL_MODE_ADMIN_CONSOLE;
    else
        next.mode = COMPANION_U5_LVGL_MODE_NORMAL;
    if (next.mode == COMPANION_U5_LVGL_MODE_NORMAL) {
        next.page = COMPANION_U5_LVGL_PAGE_FACE;
        next.menu_item = COMPANION_U5_LVGL_MENU_STATUS;
        next.game = COMPANION_U5_LVGL_GAME_NONE;
    } else {
        next.page = valid_page(ui->frame.page) ? ui->frame.page : COMPANION_U5_LVGL_PAGE_MENU;
        next.menu_item = valid_menu_item(ui->frame.menu_item) ? ui->frame.menu_item
                                                              : COMPANION_U5_LVGL_MENU_STATUS;
        next.game = valid_game(ui->frame.game) ? ui->frame.game : COMPANION_U5_LVGL_GAME_NONE;
        if (next.page == COMPANION_U5_LVGL_PAGE_PIN) {
            next.pin_length =
                ui->frame.pin_length <= sizeof(next.pin_digits) ? ui->frame.pin_length : 0U;
            next.pin_feedback = valid_pin_feedback(ui->frame.pin_feedback)
                                    ? ui->frame.pin_feedback
                                    : COMPANION_U5_LVGL_PIN_FEEDBACK_PROMPT;
            for (unsigned pin_index = 0U; pin_index < sizeof(next.pin_digits); pin_index++)
                next.pin_digits[pin_index] = ui->frame.pin_digits[pin_index];
        }
    }
    next.language = valid_language(ui->frame.language) ? ui->frame.language
                                                       : COMPANION_U5_LVGL_LANGUAGE_ENGLISH;
    next.safety_state = normal->safety_state;
    next.environment_condition = normal->environment_condition;
    next.device_status = device->status;
    next.network = device->network;
    next.privacy_attention_required = normal->privacy_attention_required;
    next.camera_privacy_state = normal->camera_privacy_state;
    next.microphone_privacy_state = normal->microphone_privacy_state;
    next.s3_network_available = normal->s3_network_available;
    next.esp12f_network_available = normal->esp12f_network_available;
    next.battery_valid = normal->battery_valid;
    next.battery_per_mille = normal->battery_per_mille;
    next.external_power_present = normal->external_power_present;
    next.environment_sample_valid = normal->environment_sample_valid;
    next.temperature_centi_c = normal->temperature_centi_c;
    next.humidity_centipercent = normal->humidity_centipercent;
    next.tof_valid = normal->tof_valid;
    next.tof_distance_mm = normal->tof_distance_mm;
    next.imu_valid = normal->imu_valid;
    next.imu_stable = normal->imu_stable;
    next.tof_freshness = sensor_freshness(normal->tof_valid, normal->tof_sample_seen);
    next.imu_freshness = sensor_freshness(normal->imu_valid, normal->imu_sample_seen);
    next.status_summary_valid = ui->frame.valid && ui->frame.status_summary_valid;
    next.environment_freshness =
        sensor_freshness(normal->environment_sample_valid, normal->environment_sample_seen);
    next.profile_relationship_freshness =
        ui->frame.valid ? ui->frame.profile_relationship_freshness : COMPANION_U5_LVGL_FACT_UNKNOWN;
    next.device_freshness =
        ui->frame.valid ? ui->frame.device_freshness : COMPANION_U5_LVGL_FACT_UNKNOWN;
    next.profile_relationship =
        ui->frame.valid ? ui->frame.profile_relationship : COMPANION_U5_LVGL_PROFILE_UNKNOWN;
    next.s3_uart_state = ui->frame.valid ? ui->frame.s3_uart_state : COMPANION_U5_S3_LINK_UNKNOWN;
    next.console_authorized =
        administrator_authorized && next.mode == COMPANION_U5_LVGL_MODE_ADMIN_CONSOLE;
    next.configuration_action_available = action_allowed(&next, administrator_authorized);
    next.profile_edit_action_available = next.configuration_action_available;
    next.profile_delete_action_available = next.configuration_action_available;
    next.recovery_action_available = next.configuration_action_available;
    next.settings_action_available = next.configuration_action_available;
    next.diagnostic_export_action_available = next.configuration_action_available;
    if (next.configuration_action_available) {
        next.pending_request = ui->frame.pending_request;
        next.request_result = ui->frame.request_result;
        next.confirmation_pending = ui->frame.confirmation_pending;
        next.confirmation_required = ui->frame.confirmation_required;
        next.request_physically_confirmed = ui->frame.request_physically_confirmed;
    } else {
        clear_pending_action(&next);
    }
    if (!copy_enum(next.safety_text, sizeof(next.safety_text), "SAFETY_",
                   (unsigned)next.safety_state) ||
        !copy_literal(next.environment_text, sizeof(next.environment_text),
                      environment_labels[next.environment_condition]) ||
        !copy_literal(next.device_text, sizeof(next.device_text),
                      device_labels[next.device_status]) ||
        !copy_enum(next.network_text, sizeof(next.network_text), "NETWORK_",
                   (unsigned)next.network) ||
        !copy_literal(next.s3_network_text, sizeof(next.s3_network_text),
                      next.s3_network_available ? "ONLINE" : "OFFLINE") ||
        !copy_literal(next.esp12f_network_text, sizeof(next.esp12f_network_text),
                      next.esp12f_network_available ? "ONLINE" : "OFFLINE") ||
        !render_privacy(next.camera_privacy_text, sizeof(next.camera_privacy_text),
                        next.camera_privacy_state) ||
        !render_privacy(next.microphone_privacy_text, sizeof(next.microphone_privacy_text),
                        next.microphone_privacy_state) ||
        !render_action_text(&next) || !render_status(&next)) {
        clear_frame(&ui->frame);
        return false;
    }
    ui->frame = next;
    return true;
}

bool companion_u5_lvgl_ui_update_status(companion_u5_lvgl_ui_t *ui,
                                        const companion_u5_lvgl_status_snapshot_t *status) {
    if (ui == NULL || !ui->frame.valid || status == NULL || !status->valid ||
        !valid_freshness(status->environment_freshness) ||
        !valid_freshness(status->profile_relationship_freshness) ||
        !valid_freshness(status->device_freshness) ||
        (unsigned)status->s3_uart_state > (unsigned)COMPANION_U5_S3_LINK_UNAVAILABLE ||
        (unsigned)status->profile_relationship >= (unsigned)COMPANION_U5_LVGL_PROFILE_COUNT) {
        if (ui != NULL)
            clear_frame(&ui->frame);
        return false;
    }
    ui->frame.status_summary_valid = true;
    ui->frame.environment_freshness = status->environment_freshness;
    ui->frame.profile_relationship_freshness = status->profile_relationship_freshness;
    ui->frame.device_freshness = status->device_freshness;
    ui->frame.profile_relationship = status->profile_relationship;
    ui->frame.s3_uart_state = status->s3_uart_state;
    ui->frame.emotion_valid = status->emotion_valid;
    ui->frame.emotion_valence = status->emotion_valence;
    ui->frame.emotion_arousal = status->emotion_arousal;
    ui->frame.emotion_confidence = status->emotion_confidence;
    if (!render_status(&ui->frame)) {
        clear_frame(&ui->frame);
        return false;
    }
    return true;
}

bool companion_u5_lvgl_ui_update_assistant_affect(
    companion_u5_lvgl_ui_t *ui, const companion_uart_assistant_affect_frame_t *affect,
    bool affect_fresh) {
    if (ui == NULL || !ui->frame.valid) {
        return false;
    }
    if (affect_fresh &&
        (affect == NULL || affect->state != COMPANION_UART_ASSISTANT_STATE_EMOTION ||
         affect->emotion <= COMPANION_UART_ASSISTANT_EMOTION_NONE ||
         affect->emotion >= COMPANION_UART_ASSISTANT_EMOTION_COUNT)) {
        return false;
    }
    ui->frame.assistant_emotion_valid = affect_fresh;
    ui->frame.assistant_emotion =
        affect_fresh ? affect->emotion : COMPANION_UART_ASSISTANT_EMOTION_NONE;
    return true;
}

bool companion_u5_lvgl_ui_touch(companion_u5_lvgl_ui_t *ui, companion_u5_lvgl_touch_event_t event,
                                bool administrator_authorized) {
    if (ui == NULL || (unsigned)event >= (unsigned)COMPANION_U5_LVGL_TOUCH_COUNT)
        return false;
    switch (event) {
    case COMPANION_U5_LVGL_TOUCH_OPEN_STATUS:
        if (!ui->frame.valid)
            return false;
        clear_pin_session(ui);
        clear_pin_input(&ui->frame);
        ui->frame.mode = COMPANION_U5_LVGL_MODE_STATUS;
        ui->frame.page = COMPANION_U5_LVGL_PAGE_MENU;
        ui->frame.menu_item = COMPANION_U5_LVGL_MENU_STATUS;
        ui->frame.console_authorized = false;
        ui->frame.configuration_action_available = false;
        ui->frame.profile_edit_action_available = false;
        ui->frame.profile_delete_action_available = false;
        ui->frame.recovery_action_available = false;
        ui->frame.settings_action_available = false;
        ui->frame.diagnostic_export_action_available = false;
        clear_pending_action(&ui->frame);
        (void)copy_literal(ui->frame.action_text, sizeof(ui->frame.action_text), "READ_ONLY");
        return true;
    case COMPANION_U5_LVGL_TOUCH_OPEN_PIN:
        if (!ui->frame.valid)
            return false;
        clear_pin_session(ui);
        ui->frame.mode = COMPANION_U5_LVGL_MODE_STATUS;
        ui->frame.page = COMPANION_U5_LVGL_PAGE_PIN;
        clear_pin_input(&ui->frame);
        ui->frame.pin_feedback = COMPANION_U5_LVGL_PIN_FEEDBACK_PROMPT;
        ui->frame.menu_item = COMPANION_U5_LVGL_MENU_STATUS;
        ui->frame.console_authorized = false;
        ui->frame.configuration_action_available = false;
        ui->frame.profile_edit_action_available = false;
        ui->frame.profile_delete_action_available = false;
        ui->frame.recovery_action_available = false;
        ui->frame.settings_action_available = false;
        ui->frame.diagnostic_export_action_available = false;
        clear_pending_action(&ui->frame);
        (void)copy_literal(ui->frame.action_text, sizeof(ui->frame.action_text), "READ_ONLY");
        return true;
    case COMPANION_U5_LVGL_TOUCH_PIN_BACKSPACE:
        if (!ui->frame.valid || ui->frame.page != COMPANION_U5_LVGL_PAGE_PIN ||
            ui->frame.pin_feedback == COMPANION_U5_LVGL_PIN_FEEDBACK_CHECKING)
            return false;
        if (ui->frame.pin_length > 0U) {
            ui->frame.pin_length--;
            ui->frame.pin_digits[ui->frame.pin_length] = '\0';
        }
        ui->frame.pin_feedback = COMPANION_U5_LVGL_PIN_FEEDBACK_PROMPT;
        return true;
    case COMPANION_U5_LVGL_TOUCH_PIN_CANCEL:
        if (!ui->frame.valid || ui->frame.page != COMPANION_U5_LVGL_PAGE_PIN)
            return false;
        clear_pin_session(ui);
        ui->frame.page = COMPANION_U5_LVGL_PAGE_FACE;
        ui->frame.mode = COMPANION_U5_LVGL_MODE_NORMAL;
        clear_pin_input(&ui->frame);
        ui->frame.pin_feedback = COMPANION_U5_LVGL_PIN_FEEDBACK_PROMPT;
        return true;
    case COMPANION_U5_LVGL_TOUCH_PIN_DIGIT_0:
    case COMPANION_U5_LVGL_TOUCH_PIN_DIGIT_1:
    case COMPANION_U5_LVGL_TOUCH_PIN_DIGIT_2:
    case COMPANION_U5_LVGL_TOUCH_PIN_DIGIT_3:
    case COMPANION_U5_LVGL_TOUCH_PIN_DIGIT_4:
    case COMPANION_U5_LVGL_TOUCH_PIN_DIGIT_5:
    case COMPANION_U5_LVGL_TOUCH_PIN_DIGIT_6:
    case COMPANION_U5_LVGL_TOUCH_PIN_DIGIT_7:
    case COMPANION_U5_LVGL_TOUCH_PIN_DIGIT_8:
    case COMPANION_U5_LVGL_TOUCH_PIN_DIGIT_9: {
        unsigned digit;
        if (!ui->frame.valid || ui->frame.page != COMPANION_U5_LVGL_PAGE_PIN ||
            ui->frame.pin_feedback == COMPANION_U5_LVGL_PIN_FEEDBACK_CHECKING ||
            ui->frame.pin_length >= sizeof(ui->frame.pin_digits))
            return false;
        digit = (unsigned)event - (unsigned)COMPANION_U5_LVGL_TOUCH_PIN_DIGIT_0;
        ui->frame.pin_digits[ui->frame.pin_length++] = (char)('0' + digit);
        ui->frame.pin_feedback = COMPANION_U5_LVGL_PIN_FEEDBACK_PROMPT;
        if (ui->frame.pin_length == sizeof(ui->frame.pin_digits)) {
            ++ui->pin_next_sequence;
            if (ui->pin_next_sequence == 0U)
                ++ui->pin_next_sequence;
            ui->pin_request.sequence = ui->pin_next_sequence;
            for (size_t index = 0U; index < sizeof(ui->pin_request.pin); ++index)
                ui->pin_request.pin[index] = ui->frame.pin_digits[index];
            ui->pin_request_pending = true;
            clear_pin_input(&ui->frame);
            ui->frame.pin_feedback = COMPANION_U5_LVGL_PIN_FEEDBACK_CHECKING;
        }
        return true;
    }
    case COMPANION_U5_LVGL_TOUCH_CLOSE_STATUS:
        if (!ui->frame.valid || ui->frame.mode != COMPANION_U5_LVGL_MODE_STATUS)
            return false;
        clear_pin_session(ui);
        ui->frame.mode = COMPANION_U5_LVGL_MODE_NORMAL;
        ui->frame.page = COMPANION_U5_LVGL_PAGE_FACE;
        ui->frame.menu_item = COMPANION_U5_LVGL_MENU_STATUS;
        ui->frame.pending_request = COMPANION_U5_LVGL_REQUEST_NONE;
        clear_pin_input(&ui->frame);
        ui->frame.pin_feedback = COMPANION_U5_LVGL_PIN_FEEDBACK_PROMPT;
        return true;
    case COMPANION_U5_LVGL_TOUCH_OPEN_CONSOLE:
        if (!administrator_authorized || !ui->frame.valid)
            return false;
        ui->frame.mode = COMPANION_U5_LVGL_MODE_ADMIN_CONSOLE;
        ui->frame.page = COMPANION_U5_LVGL_PAGE_MENU;
        ui->frame.menu_item = COMPANION_U5_LVGL_MENU_CONTROL;
        ui->frame.console_authorized = true;
        ui->frame.configuration_action_available = action_allowed(&ui->frame, true);
        ui->frame.profile_edit_action_available = ui->frame.configuration_action_available;
        ui->frame.profile_delete_action_available = ui->frame.configuration_action_available;
        ui->frame.recovery_action_available = ui->frame.configuration_action_available;
        ui->frame.settings_action_available = ui->frame.configuration_action_available;
        ui->frame.diagnostic_export_action_available = ui->frame.configuration_action_available;
        clear_pending_action(&ui->frame);
        (void)render_action_text(&ui->frame);
        return true;
    case COMPANION_U5_LVGL_TOUCH_MENU_LEFT:
        if (!ui->frame.valid || ui->frame.page != COMPANION_U5_LVGL_PAGE_MENU ||
            !valid_menu_item(ui->frame.menu_item))
            return false;
        ui->frame.menu_item = companion_u5_lvgl_menu_step(ui->frame.menu_item, -1);
        return true;
    case COMPANION_U5_LVGL_TOUCH_MENU_RIGHT:
        if (!ui->frame.valid || ui->frame.page != COMPANION_U5_LVGL_PAGE_MENU ||
            !valid_menu_item(ui->frame.menu_item))
            return false;
        ui->frame.menu_item = companion_u5_lvgl_menu_step(ui->frame.menu_item, 1);
        return true;
    case COMPANION_U5_LVGL_TOUCH_MENU_ACTIVATE_STATUS:
    case COMPANION_U5_LVGL_TOUCH_MENU_ACTIVATE_DEVICE:
    case COMPANION_U5_LVGL_TOUCH_MENU_ACTIVATE_NETWORK:
    case COMPANION_U5_LVGL_TOUCH_MENU_ACTIVATE_PRIVACY:
    case COMPANION_U5_LVGL_TOUCH_MENU_ACTIVATE_CONTROL:
    case COMPANION_U5_LVGL_TOUCH_MENU_ACTIVATE_GAMES:
    case COMPANION_U5_LVGL_TOUCH_MENU_ACTIVATE_SETTINGS: {
        companion_u5_lvgl_menu_item_t item;
        if (!companion_u5_lvgl_menu_item_from_activation_event(event, &item))
            return false;
        return companion_u5_lvgl_ui_activate_menu_item(ui, item, administrator_authorized);
    }
    case COMPANION_U5_LVGL_TOUCH_MENU_ACTIVATE:
        if (!ui->frame.valid || ui->frame.page != COMPANION_U5_LVGL_PAGE_MENU ||
            !valid_menu_item(ui->frame.menu_item))
            return false;
        if (ui->frame.menu_item == COMPANION_U5_LVGL_MENU_GAMES) {
            ui->frame.page = COMPANION_U5_LVGL_PAGE_GAME_MENU;
            ui->frame.game = COMPANION_U5_LVGL_GAME_NONE;
            return true;
        }
        ui->frame.page = COMPANION_U5_LVGL_PAGE_DETAIL;
        return true;
    case COMPANION_U5_LVGL_TOUCH_BACK:
        if (!ui->frame.valid)
            return false;
        if (ui->frame.page == COMPANION_U5_LVGL_PAGE_PIN) {
            clear_pin_session(ui);
            ui->frame.page = COMPANION_U5_LVGL_PAGE_FACE;
            ui->frame.mode = COMPANION_U5_LVGL_MODE_NORMAL;
            clear_pin_input(&ui->frame);
            ui->frame.pin_feedback = COMPANION_U5_LVGL_PIN_FEEDBACK_PROMPT;
            return true;
        }
        if (ui->frame.page == COMPANION_U5_LVGL_PAGE_GAME) {
            ui->frame.page = COMPANION_U5_LVGL_PAGE_GAME_MENU;
            return true;
        }
        if (ui->frame.page == COMPANION_U5_LVGL_PAGE_DETAIL ||
            ui->frame.page == COMPANION_U5_LVGL_PAGE_GAME_MENU) {
            ui->frame.page = COMPANION_U5_LVGL_PAGE_MENU;
            ui->frame.game = COMPANION_U5_LVGL_GAME_NONE;
            return true;
        }
        if (ui->frame.page == COMPANION_U5_LVGL_PAGE_MENU) {
            clear_pin_session(ui);
            ui->frame.mode = COMPANION_U5_LVGL_MODE_NORMAL;
            ui->frame.page = COMPANION_U5_LVGL_PAGE_FACE;
            ui->frame.menu_item = COMPANION_U5_LVGL_MENU_STATUS;
            clear_pending_action(&ui->frame);
            (void)copy_literal(ui->frame.action_text, sizeof(ui->frame.action_text), "READ_ONLY");
            return true;
        }
        return false;
    case COMPANION_U5_LVGL_TOUCH_GAME_SELECT_SNAKE:
        if (!ui->frame.valid || ui->frame.page != COMPANION_U5_LVGL_PAGE_GAME_MENU)
            return false;
        ui->frame.game = COMPANION_U5_LVGL_GAME_SNAKE;
        ui->frame.page = COMPANION_U5_LVGL_PAGE_GAME;
        return true;
    case COMPANION_U5_LVGL_TOUCH_GAME_SELECT_SOKOBAN:
    case COMPANION_U5_LVGL_TOUCH_GAME_SELECT_TETRIS:
        return false;
    case COMPANION_U5_LVGL_TOUCH_GAME_START:
        return ui->frame.valid && ui->frame.page == COMPANION_U5_LVGL_PAGE_GAME &&
               valid_game(ui->frame.game);
    case COMPANION_U5_LVGL_TOUCH_GAME_INPUT_UP:
    case COMPANION_U5_LVGL_TOUCH_GAME_INPUT_DOWN:
    case COMPANION_U5_LVGL_TOUCH_GAME_INPUT_LEFT:
    case COMPANION_U5_LVGL_TOUCH_GAME_INPUT_RIGHT:
    case COMPANION_U5_LVGL_TOUCH_GAME_INPUT_PAUSE:
        return ui->frame.valid && ui->frame.page == COMPANION_U5_LVGL_PAGE_GAME &&
               valid_game(ui->frame.game) && ui->frame.game != COMPANION_U5_LVGL_GAME_NONE;
    case COMPANION_U5_LVGL_TOUCH_CLOSE_CONSOLE:
        if (!ui->frame.valid)
            return false;
        ui->frame.mode = COMPANION_U5_LVGL_MODE_NORMAL;
        ui->frame.page = COMPANION_U5_LVGL_PAGE_FACE;
        ui->frame.menu_item = COMPANION_U5_LVGL_MENU_STATUS;
        ui->frame.console_authorized = false;
        ui->frame.configuration_action_available = false;
        ui->frame.profile_edit_action_available = false;
        ui->frame.profile_delete_action_available = false;
        ui->frame.recovery_action_available = false;
        ui->frame.settings_action_available = false;
        ui->frame.diagnostic_export_action_available = false;
        clear_pending_action(&ui->frame);
        (void)copy_literal(ui->frame.action_text, sizeof(ui->frame.action_text), "READ_ONLY");
        return true;
    case COMPANION_U5_LVGL_TOUCH_REQUEST_CONFIGURATION:
        return set_request(&ui->frame, COMPANION_U5_LVGL_REQUEST_CONFIGURATION,
                           administrator_authorized);
    case COMPANION_U5_LVGL_TOUCH_REQUEST_PROFILE_EDIT:
        return set_request(&ui->frame, COMPANION_U5_LVGL_REQUEST_PROFILE_EDIT,
                           administrator_authorized);
    case COMPANION_U5_LVGL_TOUCH_REQUEST_PROFILE_DELETE:
        return request_confirmation(&ui->frame, COMPANION_U5_LVGL_CONFIRMATION_PROFILE_DELETE,
                                    administrator_authorized);
    case COMPANION_U5_LVGL_TOUCH_CONFIRM_PROFILE_DELETE:
        return confirm_request(&ui->frame, COMPANION_U5_LVGL_CONFIRMATION_PROFILE_DELETE,
                               COMPANION_U5_LVGL_REQUEST_PROFILE_DELETE, administrator_authorized);
    case COMPANION_U5_LVGL_TOUCH_REQUEST_RECOVERY:
        return request_confirmation(&ui->frame, COMPANION_U5_LVGL_CONFIRMATION_RECOVERY,
                                    administrator_authorized);
    case COMPANION_U5_LVGL_TOUCH_CONFIRM_RECOVERY:
        return confirm_request(&ui->frame, COMPANION_U5_LVGL_CONFIRMATION_RECOVERY,
                               COMPANION_U5_LVGL_REQUEST_RECOVERY, administrator_authorized);
    case COMPANION_U5_LVGL_TOUCH_REQUEST_SETTINGS:
        return set_request(&ui->frame, COMPANION_U5_LVGL_REQUEST_SETTINGS,
                           administrator_authorized);
    case COMPANION_U5_LVGL_TOUCH_REQUEST_DIAGNOSTIC_EXPORT:
        return set_request(&ui->frame, COMPANION_U5_LVGL_REQUEST_DIAGNOSTIC_EXPORT,
                           administrator_authorized);
    case COMPANION_U5_LVGL_TOUCH_CANCEL_ACTION:
        if (!action_allowed(&ui->frame, administrator_authorized))
            return false;
        clear_pending_action(&ui->frame);
        return render_action_text(&ui->frame);
    case COMPANION_U5_LVGL_TOUCH_SET_LANGUAGE_ENGLISH:
    case COMPANION_U5_LVGL_TOUCH_SET_LANGUAGE_CHINESE:
        /* Display language is a non-privileged presentation preference. It
         * never changes authorization, pending actions, safety state, or
         * physical authority. Only the settings detail page may change it. */
        if (!ui->frame.valid || ui->frame.page != COMPANION_U5_LVGL_PAGE_DETAIL ||
            ui->frame.menu_item != COMPANION_U5_LVGL_MENU_SETTINGS)
            return false;
        ui->frame.language = event == COMPANION_U5_LVGL_TOUCH_SET_LANGUAGE_CHINESE
                                 ? COMPANION_U5_LVGL_LANGUAGE_CHINESE
                                 : COMPANION_U5_LVGL_LANGUAGE_ENGLISH;
        return true;
    default:
        return event == COMPANION_U5_LVGL_TOUCH_NONE;
    }
}

bool companion_u5_lvgl_ui_activate_menu_item(companion_u5_lvgl_ui_t *ui,
                                             companion_u5_lvgl_menu_item_t item,
                                             bool administrator_authorized) {
    companion_u5_lvgl_menu_item_t previous;
    if (ui == NULL || !valid_menu_item(item) || !ui->frame.valid ||
        ui->frame.page != COMPANION_U5_LVGL_PAGE_MENU) {
        return false;
    }
    previous = ui->frame.menu_item;
    ui->frame.menu_item = item;
    if (!companion_u5_lvgl_ui_touch(ui, COMPANION_U5_LVGL_TOUCH_MENU_ACTIVATE,
                                    administrator_authorized)) {
        ui->frame.menu_item = previous;
        return false;
    }
    return true;
}

void companion_u5_lvgl_ui_revoke_authorization(companion_u5_lvgl_ui_t *ui) {
    if (ui == NULL)
        return;
    clear_pin_session(ui);
    ui->frame.mode = COMPANION_U5_LVGL_MODE_NORMAL;
    ui->frame.page = COMPANION_U5_LVGL_PAGE_FACE;
    ui->frame.menu_item = COMPANION_U5_LVGL_MENU_STATUS;
    ui->frame.console_authorized = false;
    ui->frame.configuration_action_available = false;
    ui->frame.profile_edit_action_available = false;
    ui->frame.profile_delete_action_available = false;
    ui->frame.recovery_action_available = false;
    ui->frame.settings_action_available = false;
    ui->frame.diagnostic_export_action_available = false;
    clear_pending_action(&ui->frame);
    clear_pin_input(&ui->frame);
    ui->frame.pin_feedback = COMPANION_U5_LVGL_PIN_FEEDBACK_PROMPT;
    if (ui->frame.valid)
        (void)copy_literal(ui->frame.action_text, sizeof(ui->frame.action_text), "READ_ONLY");
}

bool companion_u5_lvgl_ui_take_pin_request(companion_u5_lvgl_ui_t *ui,
                                           companion_uart_pin_verify_frame_t *request,
                                           uint32_t now_ms) {
    if (ui == NULL || request == NULL || !ui->frame.valid ||
        ui->frame.page != COMPANION_U5_LVGL_PAGE_PIN || !ui->pin_request_pending)
        return false;
    *request = ui->pin_request;
    volatile char *pin = ui->pin_request.pin;
    for (size_t index = 0U; index < sizeof(ui->pin_request.pin); ++index)
        pin[index] = '\0';
    ui->pin_request_pending = false;
    ui->pin_started_at_ms = now_ms;
    return true;
}

bool companion_u5_lvgl_ui_pin_result(companion_u5_lvgl_ui_t *ui, uint32_t sequence,
                                     companion_uart_pin_status_t status) {
    if (ui == NULL || !ui->frame.valid || sequence == 0U || sequence != ui->pin_request.sequence ||
        (unsigned)status >= COMPANION_UART_PIN_STATUS_COUNT)
        return false;
    if (ui->pin_authenticated) {
        if (status == COMPANION_UART_PIN_ACCEPTED)
            return false;
        companion_u5_lvgl_ui_revoke_authorization(ui);
        return true;
    }
    if (ui->frame.page != COMPANION_U5_LVGL_PAGE_PIN || ui->pin_request_pending ||
        ui->frame.pin_feedback != COMPANION_U5_LVGL_PIN_FEEDBACK_CHECKING)
        return false;
    if (status == COMPANION_UART_PIN_ACCEPTED) {
        ui->pin_authenticated = true;
        ui->frame.pin_feedback = COMPANION_U5_LVGL_PIN_FEEDBACK_PROMPT;
        ui->frame.page = COMPANION_U5_LVGL_PAGE_MENU;
        return true;
    }
    clear_pin_session(ui);
    switch (status) {
    case COMPANION_UART_PIN_DENIED:
        ui->frame.pin_feedback = COMPANION_U5_LVGL_PIN_FEEDBACK_DENIED;
        break;
    case COMPANION_UART_PIN_LOCKED:
        ui->frame.pin_feedback = COMPANION_U5_LVGL_PIN_FEEDBACK_LOCKED;
        break;
    case COMPANION_UART_PIN_OWNER_REQUIRED:
        ui->frame.pin_feedback = COMPANION_U5_LVGL_PIN_FEEDBACK_OWNER_REQUIRED;
        break;
    default:
        ui->frame.pin_feedback = COMPANION_U5_LVGL_PIN_FEEDBACK_AUTH_SERVICE_UNAVAILABLE;
        break;
    }
    return true;
}

bool companion_u5_lvgl_ui_expire_pin(companion_u5_lvgl_ui_t *ui, uint32_t now_ms) {
    return ui != NULL && !ui->pin_request_pending &&
           ui->frame.pin_feedback == COMPANION_U5_LVGL_PIN_FEEDBACK_CHECKING &&
           (uint32_t)(now_ms - ui->pin_started_at_ms) >= LOCAL_PIN_TIMEOUT_MS &&
           companion_u5_lvgl_ui_pin_result(ui, ui->pin_request.sequence,
                                           COMPANION_UART_PIN_UNAVAILABLE);
}

companion_u5_lvgl_request_t companion_u5_lvgl_ui_take_request(companion_u5_lvgl_ui_t *ui,
                                                              bool administrator_authorized) {
    companion_u5_lvgl_request_t request;
    if (ui == NULL)
        return COMPANION_U5_LVGL_REQUEST_NONE;
    if (!action_allowed(&ui->frame, administrator_authorized)) {
        clear_pending_action(&ui->frame);
        return COMPANION_U5_LVGL_REQUEST_NONE;
    }
    if (ui->frame.pending_request == COMPANION_U5_LVGL_REQUEST_NONE ||
        ui->frame.confirmation_required || !ui->frame.request_physically_confirmed)
        return COMPANION_U5_LVGL_REQUEST_NONE;
    request = ui->frame.pending_request;
    ui->frame.pending_request = COMPANION_U5_LVGL_REQUEST_NONE;
    ui->frame.request_physically_confirmed = false;
    (void)render_action_text(&ui->frame);
    return request;
}

bool companion_u5_lvgl_ui_confirm_request(companion_u5_lvgl_ui_t *ui,
                                          bool administrator_authorized) {
    if (ui == NULL || !action_allowed(&ui->frame, administrator_authorized) ||
        ui->frame.pending_request == COMPANION_U5_LVGL_REQUEST_NONE ||
        !ui->frame.confirmation_required || ui->frame.request_physically_confirmed)
        return false;
    ui->frame.confirmation_required = false;
    ui->frame.request_physically_confirmed = true;
    return render_action_text(&ui->frame);
}

bool companion_u5_lvgl_ui_set_request_result(companion_u5_lvgl_ui_t *ui,
                                             companion_u5_lvgl_request_result_t result) {
    if (ui == NULL || !ui->frame.valid ||
        ui->frame.pending_request != COMPANION_U5_LVGL_REQUEST_NONE ||
        ui->frame.confirmation_pending != COMPANION_U5_LVGL_CONFIRMATION_NONE ||
        result <= COMPANION_U5_LVGL_REQUEST_RESULT_NONE ||
        result >= COMPANION_U5_LVGL_REQUEST_RESULT_COUNT) {
        return false;
    }
    ui->frame.request_result = result;
    return render_action_text(&ui->frame);
}
