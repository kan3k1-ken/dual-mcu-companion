#include "lvgl_binding.h"

static void expire_authorization(companion_u5_lvgl_binding_t *binding) {
    if (binding == NULL || !binding->administrator_authorized ||
        !binding->authorization_clock_valid)
        return;
    if ((uint32_t)(binding->last_tick_ms - binding->authorization_granted_at_ms) >=
        COMPANION_LVGL_AUTHORIZATION_LIFETIME_MS) {
        binding->administrator_authorized = false;
        binding->authorization_rearm_required = true;
        binding->pending_touch_event = COMPANION_U5_LVGL_TOUCH_NONE;
        binding->touch_pending = false;
        companion_u5_lvgl_ui_revoke_authorization(&binding->ui);
    }
}

bool companion_u5_lvgl_binding_startup(companion_u5_lvgl_binding_t *binding) {
    if (binding == NULL)
        return false;
    if (binding->started)
        return true;
    companion_u5_lvgl_ui_init(&binding->ui);
    binding->started = true;
    binding->touch_adapter = NULL;
    binding->touch_context = NULL;
    binding->administrator_authorized = false;
    binding->pending_touch_event = COMPANION_U5_LVGL_TOUCH_NONE;
    binding->touch_pending = false;
    binding->authorization_clock_valid = false;
    binding->authorization_rearm_required = false;
    binding->confirmation_sampled = false;
    binding->confirmation_pressed = false;
    binding->confirmation_armed = false;
    binding->confirmation_changed_at_ms = 0U;
    return true;
}

void companion_u5_lvgl_binding_shutdown(companion_u5_lvgl_binding_t *binding) {
    if (binding == NULL)
        return;
    companion_u5_lvgl_ui_init(&binding->ui);
    binding->started = false;
    binding->touch_adapter = NULL;
    binding->touch_context = NULL;
    binding->administrator_authorized = false;
    binding->pending_touch_event = COMPANION_U5_LVGL_TOUCH_NONE;
    binding->touch_pending = false;
    binding->authorization_clock_valid = false;
    binding->authorization_rearm_required = false;
    binding->confirmation_sampled = false;
    binding->confirmation_pressed = false;
    binding->confirmation_armed = false;
    binding->confirmation_changed_at_ms = 0U;
}

bool companion_u5_lvgl_binding_update(companion_u5_lvgl_binding_t *binding,
                                      const companion_u5_ui_normal_state_t *normal,
                                      const companion_u5_device_status_result_t *device) {
#if defined(COMPANION_LVGL_AVAILABLE) && COMPANION_LVGL_AVAILABLE
    if (binding == NULL || !binding->started)
        return false;
    return companion_u5_lvgl_ui_update(&binding->ui, normal, device,
                                       binding->administrator_authorized);
#else
    (void)binding;
    (void)normal;
    (void)device;
    return false;
#endif
}

bool companion_u5_lvgl_binding_update_status(companion_u5_lvgl_binding_t *binding,
                                             const companion_u5_lvgl_status_snapshot_t *status) {
#if defined(COMPANION_LVGL_AVAILABLE) && COMPANION_LVGL_AVAILABLE
    if (binding == NULL || !binding->started)
        return false;
    return companion_u5_lvgl_ui_update_status(&binding->ui, status);
#else
    (void)binding;
    (void)status;
    return false;
#endif
}

bool companion_u5_lvgl_binding_tick(companion_u5_lvgl_binding_t *binding, uint32_t now_ms) {
    if (binding == NULL || !binding->started)
        return false;
    binding->last_tick_ms = now_ms;
    binding->authorization_clock_valid = true;
    expire_authorization(binding);
    if (binding->touch_adapter != NULL) {
        companion_u5_lvgl_touch_event_t event = COMPANION_U5_LVGL_TOUCH_NONE;
        if (binding->touch_adapter(binding->touch_context, &event)) {
            if ((unsigned)event >= (unsigned)COMPANION_U5_LVGL_TOUCH_COUNT)
                return false;
            if (binding->touch_pending)
                return false;
            binding->pending_touch_event = event;
            binding->touch_pending = true;
        }
    }
    if (binding->touch_pending) {
        companion_u5_lvgl_touch_event_t event = binding->pending_touch_event;
        binding->touch_pending = false;
        return companion_u5_lvgl_binding_touch(binding, event);
    }
    return true;
}

bool companion_u5_lvgl_binding_touch(companion_u5_lvgl_binding_t *binding,
                                     companion_u5_lvgl_touch_event_t event) {
#if defined(COMPANION_LVGL_AVAILABLE) && COMPANION_LVGL_AVAILABLE
    if (binding == NULL || !binding->started)
        return false;
    expire_authorization(binding);
    return companion_u5_lvgl_ui_touch(&binding->ui, event, binding->administrator_authorized);
#else
    (void)binding;
    (void)event;
    return false;
#endif
}

companion_u5_lvgl_request_t
companion_u5_lvgl_binding_take_request(companion_u5_lvgl_binding_t *binding) {
    if (binding == NULL || !binding->started)
        return COMPANION_U5_LVGL_REQUEST_NONE;
    expire_authorization(binding);
    return companion_u5_lvgl_ui_take_request(&binding->ui, binding->administrator_authorized);
}

bool companion_u5_lvgl_binding_service_request(companion_u5_lvgl_binding_t *binding,
                                               companion_u5_lvgl_request_handler_fn handler,
                                               void *context) {
    companion_u5_lvgl_request_t request;
    companion_u5_lvgl_request_result_t result;

    if (binding == NULL || !binding->started || handler == NULL) {
        return false;
    }
    request = companion_u5_lvgl_binding_take_request(binding);
    if (request == COMPANION_U5_LVGL_REQUEST_NONE) {
        return true;
    }
    result = handler(context, request);
    return companion_u5_lvgl_ui_set_request_result(&binding->ui, result);
}

void companion_u5_lvgl_binding_set_authorization(companion_u5_lvgl_binding_t *binding,
                                                 bool administrator_authorized, uint32_t now_ms) {
    if (binding == NULL || !binding->started)
        return;
    if (!administrator_authorized) {
        binding->administrator_authorized = false;
        binding->authorization_rearm_required = false;
        binding->pending_touch_event = COMPANION_U5_LVGL_TOUCH_NONE;
        binding->touch_pending = false;
        companion_u5_lvgl_ui_revoke_authorization(&binding->ui);
        return;
    }
    binding->last_tick_ms = now_ms;
    binding->authorization_clock_valid = true;
    expire_authorization(binding);
    if (!binding->administrator_authorized && !binding->authorization_rearm_required) {
        binding->administrator_authorized = true;
        binding->authorization_granted_at_ms = now_ms;
    }
}

bool companion_u5_lvgl_binding_sample_confirmation(companion_u5_lvgl_binding_t *binding,
                                                   bool pressed, uint32_t now_ms) {
    if (binding == NULL || !binding->started)
        return false;
    const bool was_authorized = binding->administrator_authorized;
    binding->last_tick_ms = now_ms;
    binding->authorization_clock_valid = true;
    expire_authorization(binding);
    if (!binding->ui.pin_authenticated) {
        binding->confirmation_armed = false;
        if (binding->administrator_authorized || binding->authorization_rearm_required)
            companion_u5_lvgl_binding_set_authorization(binding, false, now_ms);
    }
    const bool changed = was_authorized && !binding->administrator_authorized;
    if (!binding->confirmation_sampled || pressed != binding->confirmation_pressed) {
        binding->confirmation_sampled = true;
        binding->confirmation_pressed = pressed;
        binding->confirmation_changed_at_ms = now_ms;
        return changed;
    }
    if ((uint32_t)(now_ms - binding->confirmation_changed_at_ms) <
        COMPANION_LVGL_CONFIRMATION_DEBOUNCE_MS)
        return changed;
    if (!pressed) {
        binding->confirmation_armed = binding->ui.pin_authenticated;
        return changed;
    }
    if (!binding->confirmation_armed)
        return changed;
    binding->confirmation_armed = false;
    if (!binding->ui.pin_authenticated)
        return changed;
    if (binding->administrator_authorized) {
        return companion_u5_lvgl_ui_confirm_request(&binding->ui, true) || changed;
    }
    companion_u5_lvgl_binding_set_authorization(binding, true, now_ms);
    return companion_u5_lvgl_binding_touch(binding, COMPANION_U5_LVGL_TOUCH_OPEN_CONSOLE);
}

void companion_u5_lvgl_binding_set_touch_adapter(companion_u5_lvgl_binding_t *binding,
                                                 companion_u5_lvgl_touch_adapter_fn adapter,
                                                 void *context) {
    if (binding != NULL) {
        binding->touch_adapter = adapter;
        binding->touch_context = context;
    }
}
