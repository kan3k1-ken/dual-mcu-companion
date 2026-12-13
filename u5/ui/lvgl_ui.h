#ifndef COMPANION_U5_LVGL_UI_H
#define COMPANION_U5_LVGL_UI_H

#include "device_status_service.h"
#include "s3_link_supervisor.h"
#include "ui_state.h"
#include "uart_protocol.h"

#include <stdbool.h>
#include <stddef.h>

#define COMPANION_U5_LVGL_SAFETY_TEXT_SIZE 24U
#define COMPANION_U5_LVGL_ENVIRONMENT_TEXT_SIZE 24U
#define COMPANION_U5_LVGL_DEVICE_TEXT_SIZE 24U
#define COMPANION_U5_LVGL_NETWORK_TEXT_SIZE 16U
#define COMPANION_U5_LVGL_PRIVACY_TEXT_SIZE 12U
#define COMPANION_U5_LVGL_ACTION_TEXT_SIZE 32U
#define COMPANION_U5_LVGL_STATUS_ENVIRONMENT_TEXT_SIZE 24U
#define COMPANION_U5_LVGL_STATUS_PROFILE_TEXT_SIZE 24U
#define COMPANION_U5_LVGL_STATUS_DEVICE_TEXT_SIZE 24U
#define COMPANION_U5_LVGL_BATTERY_TEXT_SIZE 8U

typedef enum {
    COMPANION_U5_LVGL_MODE_NORMAL = 0,
    COMPANION_U5_LVGL_MODE_STATUS,
    COMPANION_U5_LVGL_MODE_ADMIN_CONSOLE,
    COMPANION_U5_LVGL_MODE_COUNT
} companion_u5_lvgl_mode_t;

/* The page is UI-task-owned semantic state. It intentionally does not live
 * in the LVGL view so sensor/status refreshes cannot reset navigation. */
typedef enum {
    COMPANION_U5_LVGL_PAGE_FACE = 0,
    COMPANION_U5_LVGL_PAGE_PIN,
    COMPANION_U5_LVGL_PAGE_MENU,
    COMPANION_U5_LVGL_PAGE_DETAIL,
    COMPANION_U5_LVGL_PAGE_GAME_MENU,
    COMPANION_U5_LVGL_PAGE_GAME,
    COMPANION_U5_LVGL_PAGE_COUNT
} companion_u5_lvgl_page_t;

typedef enum {
    COMPANION_U5_LVGL_GAME_NONE = 0,
    COMPANION_U5_LVGL_GAME_SNAKE,
    COMPANION_U5_LVGL_GAME_SOKOBAN,
    COMPANION_U5_LVGL_GAME_TETRIS,
    COMPANION_U5_LVGL_GAME_COUNT
} companion_u5_lvgl_game_t;

typedef enum {
    COMPANION_U5_LVGL_LANGUAGE_ENGLISH = 0,
    COMPANION_U5_LVGL_LANGUAGE_CHINESE,
    COMPANION_U5_LVGL_LANGUAGE_COUNT
} companion_u5_lvgl_language_t;

typedef enum {
    COMPANION_U5_LVGL_PIN_FEEDBACK_PROMPT = 0,
    COMPANION_U5_LVGL_PIN_FEEDBACK_AUTH_SERVICE_UNAVAILABLE,
    COMPANION_U5_LVGL_PIN_FEEDBACK_CHECKING,
    COMPANION_U5_LVGL_PIN_FEEDBACK_DENIED,
    COMPANION_U5_LVGL_PIN_FEEDBACK_LOCKED,
    COMPANION_U5_LVGL_PIN_FEEDBACK_OWNER_REQUIRED,
    COMPANION_U5_LVGL_PIN_FEEDBACK_COUNT
} companion_u5_lvgl_pin_feedback_t;

typedef enum {
    COMPANION_U5_LVGL_MENU_STATUS = 0,
    COMPANION_U5_LVGL_MENU_DEVICE,
    COMPANION_U5_LVGL_MENU_NETWORK,
    COMPANION_U5_LVGL_MENU_PRIVACY,
    COMPANION_U5_LVGL_MENU_CONTROL,
    COMPANION_U5_LVGL_MENU_GAMES,
    COMPANION_U5_LVGL_MENU_SETTINGS,
    COMPANION_U5_LVGL_MENU_COUNT
} companion_u5_lvgl_menu_item_t;

/* Menu navigation is a pure modulo ring.  The renderer and touch state
 * machine use these same helpers so the visible neighbours cannot diverge
 * from the selected-item semantics at either end of the ring. */
companion_u5_lvgl_menu_item_t companion_u5_lvgl_menu_step(companion_u5_lvgl_menu_item_t item,
                                                          int8_t delta);
int8_t companion_u5_lvgl_menu_relative_position(companion_u5_lvgl_menu_item_t item,
                                                companion_u5_lvgl_menu_item_t selected);
bool companion_u5_lvgl_menu_window(companion_u5_lvgl_menu_item_t selected,
                                   companion_u5_lvgl_menu_item_t *previous,
                                   companion_u5_lvgl_menu_item_t *current,
                                   companion_u5_lvgl_menu_item_t *next);

typedef enum {
    COMPANION_U5_LVGL_TOUCH_NONE = 0,
    COMPANION_U5_LVGL_TOUCH_OPEN_STATUS,
    /* Physical lock-screen swipe: open the PIN surface before the menu. */
    COMPANION_U5_LVGL_TOUCH_OPEN_PIN,
    COMPANION_U5_LVGL_TOUCH_PIN_DIGIT_0,
    COMPANION_U5_LVGL_TOUCH_PIN_DIGIT_1,
    COMPANION_U5_LVGL_TOUCH_PIN_DIGIT_2,
    COMPANION_U5_LVGL_TOUCH_PIN_DIGIT_3,
    COMPANION_U5_LVGL_TOUCH_PIN_DIGIT_4,
    COMPANION_U5_LVGL_TOUCH_PIN_DIGIT_5,
    COMPANION_U5_LVGL_TOUCH_PIN_DIGIT_6,
    COMPANION_U5_LVGL_TOUCH_PIN_DIGIT_7,
    COMPANION_U5_LVGL_TOUCH_PIN_DIGIT_8,
    COMPANION_U5_LVGL_TOUCH_PIN_DIGIT_9,
    COMPANION_U5_LVGL_TOUCH_PIN_BACKSPACE,
    COMPANION_U5_LVGL_TOUCH_PIN_CANCEL,
    COMPANION_U5_LVGL_TOUCH_CLOSE_STATUS,
    COMPANION_U5_LVGL_TOUCH_OPEN_CONSOLE,
    COMPANION_U5_LVGL_TOUCH_CLOSE_CONSOLE,
    COMPANION_U5_LVGL_TOUCH_MENU_LEFT,
    COMPANION_U5_LVGL_TOUCH_MENU_RIGHT,
    COMPANION_U5_LVGL_TOUCH_MENU_ACTIVATE,
    /* LVGL card callbacks carry the concrete visible card identity so a tap
     * on a side preview opens that card directly instead of re-activating the
     * previously selected item. */
    COMPANION_U5_LVGL_TOUCH_MENU_ACTIVATE_STATUS,
    COMPANION_U5_LVGL_TOUCH_MENU_ACTIVATE_DEVICE,
    COMPANION_U5_LVGL_TOUCH_MENU_ACTIVATE_NETWORK,
    COMPANION_U5_LVGL_TOUCH_MENU_ACTIVATE_PRIVACY,
    COMPANION_U5_LVGL_TOUCH_MENU_ACTIVATE_CONTROL,
    COMPANION_U5_LVGL_TOUCH_MENU_ACTIVATE_GAMES,
    COMPANION_U5_LVGL_TOUCH_MENU_ACTIVATE_SETTINGS,
    COMPANION_U5_LVGL_TOUCH_BACK,
    COMPANION_U5_LVGL_TOUCH_REQUEST_CONFIGURATION,
    COMPANION_U5_LVGL_TOUCH_REQUEST_PROFILE_EDIT,
    COMPANION_U5_LVGL_TOUCH_REQUEST_PROFILE_DELETE,
    COMPANION_U5_LVGL_TOUCH_CONFIRM_PROFILE_DELETE,
    COMPANION_U5_LVGL_TOUCH_REQUEST_RECOVERY,
    COMPANION_U5_LVGL_TOUCH_CONFIRM_RECOVERY,
    COMPANION_U5_LVGL_TOUCH_REQUEST_SETTINGS,
    COMPANION_U5_LVGL_TOUCH_REQUEST_DIAGNOSTIC_EXPORT,
    COMPANION_U5_LVGL_TOUCH_CANCEL_ACTION,
    COMPANION_U5_LVGL_TOUCH_SET_LANGUAGE_ENGLISH,
    COMPANION_U5_LVGL_TOUCH_SET_LANGUAGE_CHINESE,
    COMPANION_U5_LVGL_TOUCH_GAME_SELECT_SNAKE,
    COMPANION_U5_LVGL_TOUCH_GAME_SELECT_SOKOBAN,
    COMPANION_U5_LVGL_TOUCH_GAME_SELECT_TETRIS,
    COMPANION_U5_LVGL_TOUCH_GAME_START,
    COMPANION_U5_LVGL_TOUCH_GAME_INPUT_UP,
    COMPANION_U5_LVGL_TOUCH_GAME_INPUT_DOWN,
    COMPANION_U5_LVGL_TOUCH_GAME_INPUT_LEFT,
    COMPANION_U5_LVGL_TOUCH_GAME_INPUT_RIGHT,
    COMPANION_U5_LVGL_TOUCH_GAME_INPUT_PAUSE,
    COMPANION_U5_LVGL_TOUCH_COUNT
} companion_u5_lvgl_touch_event_t;

/* When LVGL recognizes a control click from the same released touch as a
 * page-level gesture, keep the control's semantic event. */
bool companion_u5_lvgl_ui_resolve_touch_event(bool gesture_event_is_new,
                                              companion_u5_lvgl_touch_event_t gesture_event,
                                              companion_u5_lvgl_touch_event_t view_event,
                                              companion_u5_lvgl_touch_event_t *resolved_event);

companion_u5_lvgl_touch_event_t
companion_u5_lvgl_menu_activation_event(companion_u5_lvgl_menu_item_t item);
bool companion_u5_lvgl_menu_item_from_activation_event(companion_u5_lvgl_touch_event_t event,
                                                       companion_u5_lvgl_menu_item_t *item);

typedef enum {
    COMPANION_U5_LVGL_REQUEST_NONE = 0,
    COMPANION_U5_LVGL_REQUEST_CONFIGURATION,
    COMPANION_U5_LVGL_REQUEST_PROFILE_EDIT,
    COMPANION_U5_LVGL_REQUEST_PROFILE_DELETE,
    COMPANION_U5_LVGL_REQUEST_RECOVERY,
    COMPANION_U5_LVGL_REQUEST_SETTINGS,
    COMPANION_U5_LVGL_REQUEST_DIAGNOSTIC_EXPORT,
    COMPANION_U5_LVGL_REQUEST_COUNT
} companion_u5_lvgl_request_t;

typedef enum {
    COMPANION_U5_LVGL_REQUEST_RESULT_NONE = 0,
    COMPANION_U5_LVGL_REQUEST_RESULT_QUEUED,
    COMPANION_U5_LVGL_REQUEST_RESULT_UNAVAILABLE,
    COMPANION_U5_LVGL_REQUEST_RESULT_BUSY,
    COMPANION_U5_LVGL_REQUEST_RESULT_FAILED,
    COMPANION_U5_LVGL_REQUEST_RESULT_COUNT
} companion_u5_lvgl_request_result_t;

typedef enum {
    COMPANION_U5_LVGL_CONFIRMATION_NONE = 0,
    COMPANION_U5_LVGL_CONFIRMATION_PROFILE_DELETE,
    COMPANION_U5_LVGL_CONFIRMATION_RECOVERY,
    COMPANION_U5_LVGL_CONFIRMATION_COUNT
} companion_u5_lvgl_confirmation_t;

typedef enum {
    COMPANION_U5_LVGL_FACT_UNKNOWN = 0,
    COMPANION_U5_LVGL_FACT_CURRENT,
    COMPANION_U5_LVGL_FACT_STALE,
    COMPANION_U5_LVGL_FACT_COUNT
} companion_u5_lvgl_fact_freshness_t;

typedef enum {
    COMPANION_U5_LVGL_PROFILE_UNKNOWN = 0,
    COMPANION_U5_LVGL_PROFILE_RECOGNIZED,
    COMPANION_U5_LVGL_PROFILE_UNRECOGNIZED,
    COMPANION_U5_LVGL_PROFILE_ATTENTION,
    COMPANION_U5_LVGL_PROFILE_COUNT
} companion_u5_lvgl_profile_relationship_t;

typedef struct {
    bool valid;
    companion_u5_lvgl_fact_freshness_t environment_freshness;
    companion_u5_lvgl_fact_freshness_t profile_relationship_freshness;
    companion_u5_lvgl_fact_freshness_t device_freshness;
    companion_u5_lvgl_profile_relationship_t profile_relationship;
    companion_u5_s3_link_state_t s3_uart_state;
    bool emotion_valid;
    int16_t emotion_valence;
    uint16_t emotion_arousal;
    uint16_t emotion_confidence;
} companion_u5_lvgl_status_snapshot_t;

typedef struct {
    bool valid;
    companion_u5_lvgl_mode_t mode;
    companion_u5_lvgl_page_t page;
    companion_u5_lvgl_menu_item_t menu_item;
    companion_u5_lvgl_game_t game;
    companion_u5_lvgl_language_t language;
    companion_safety_state_t safety_state;
    companion_environment_condition_t environment_condition;
    companion_u5_device_status_t device_status;
    companion_u5_network_state_t network;
    bool privacy_attention_required;
    companion_physical_resource_state_t camera_privacy_state;
    companion_physical_resource_state_t microphone_privacy_state;
    bool s3_network_available;
    bool esp12f_network_available;
    companion_u5_s3_link_state_t s3_uart_state;
    bool battery_valid;
    uint16_t battery_per_mille;
    bool external_power_present;
    bool status_summary_valid;
    bool console_authorized;
    bool configuration_action_available;
    bool profile_edit_action_available;
    bool profile_delete_action_available;
    bool recovery_action_available;
    bool settings_action_available;
    bool diagnostic_export_action_available;
    companion_u5_lvgl_request_t pending_request;
    companion_u5_lvgl_request_result_t request_result;
    companion_u5_lvgl_confirmation_t confirmation_pending;
    bool confirmation_required;
    bool request_physically_confirmed;
    companion_u5_lvgl_pin_feedback_t pin_feedback;
    uint8_t pin_length;
    char pin_digits[4];
    companion_u5_lvgl_fact_freshness_t environment_freshness;
    companion_u5_lvgl_fact_freshness_t profile_relationship_freshness;
    companion_u5_lvgl_fact_freshness_t device_freshness;
    companion_u5_lvgl_profile_relationship_t profile_relationship;
    char safety_text[COMPANION_U5_LVGL_SAFETY_TEXT_SIZE];
    char environment_text[COMPANION_U5_LVGL_ENVIRONMENT_TEXT_SIZE];
    char device_text[COMPANION_U5_LVGL_DEVICE_TEXT_SIZE];
    char network_text[COMPANION_U5_LVGL_NETWORK_TEXT_SIZE];
    char s3_network_text[COMPANION_U5_LVGL_NETWORK_TEXT_SIZE];
    char esp12f_network_text[COMPANION_U5_LVGL_NETWORK_TEXT_SIZE];
    char camera_privacy_text[COMPANION_U5_LVGL_PRIVACY_TEXT_SIZE];
    char microphone_privacy_text[COMPANION_U5_LVGL_PRIVACY_TEXT_SIZE];
    char action_text[COMPANION_U5_LVGL_ACTION_TEXT_SIZE];
    char status_environment_text[COMPANION_U5_LVGL_STATUS_ENVIRONMENT_TEXT_SIZE];
    char status_profile_text[COMPANION_U5_LVGL_STATUS_PROFILE_TEXT_SIZE];
    char status_device_text[COMPANION_U5_LVGL_STATUS_DEVICE_TEXT_SIZE];
    companion_u5_lvgl_fact_freshness_t tof_freshness;
    companion_u5_lvgl_fact_freshness_t imu_freshness;
    bool environment_sample_valid;
    int16_t temperature_centi_c;
    uint16_t humidity_centipercent;
    bool tof_valid;
    uint16_t tof_distance_mm;
    bool imu_valid;
    bool imu_stable;
    bool emotion_valid;
    int16_t emotion_valence;
    uint16_t emotion_arousal;
    uint16_t emotion_confidence;
    bool assistant_emotion_valid;
    companion_uart_assistant_emotion_t assistant_emotion;
} companion_u5_lvgl_frame_t;

typedef struct {
    companion_u5_lvgl_frame_t frame;
    companion_uart_pin_verify_frame_t pin_request;
    uint32_t pin_next_sequence;
    uint32_t pin_started_at_ms;
    bool pin_request_pending;
    bool pin_authenticated;
} companion_u5_lvgl_ui_t;

/* Application-task/host-test contract: the caller owns `ui` and immutable
 * input snapshots for the duration of each synchronous call. Calls do not
 * allocate, block, access hardware, or retain input pointers. Invalid or
 * incoherent snapshots clear the frame and return false. Touch calls accept
 * semantic events only; requests are single-consumer and fail closed when
 * administrator authorization is absent or revoked. */
void companion_u5_lvgl_ui_init(companion_u5_lvgl_ui_t *ui);
/* Publish a truthful read-only frame before the first sensor/runtime sample.
 * Unknown hardware facts remain unknown and all privileged actions stay off. */
void companion_u5_lvgl_ui_bootstrap(companion_u5_lvgl_ui_t *ui);
bool companion_u5_lvgl_ui_update(companion_u5_lvgl_ui_t *ui,
                                 const companion_u5_ui_normal_state_t *normal,
                                 const companion_u5_device_status_result_t *device,
                                 bool administrator_authorized);
bool companion_u5_lvgl_ui_update_status(companion_u5_lvgl_ui_t *ui,
                                        const companion_u5_lvgl_status_snapshot_t *status);
bool companion_u5_lvgl_ui_update_assistant_affect(
    companion_u5_lvgl_ui_t *ui, const companion_uart_assistant_affect_frame_t *affect,
    bool affect_fresh);
bool companion_u5_lvgl_ui_touch(companion_u5_lvgl_ui_t *ui, companion_u5_lvgl_touch_event_t event,
                                bool administrator_authorized);
bool companion_u5_lvgl_ui_activate_menu_item(companion_u5_lvgl_ui_t *ui,
                                             companion_u5_lvgl_menu_item_t item,
                                             bool administrator_authorized);
void companion_u5_lvgl_ui_revoke_authorization(companion_u5_lvgl_ui_t *ui);
bool companion_u5_lvgl_ui_take_pin_request(companion_u5_lvgl_ui_t *ui,
                                           companion_uart_pin_verify_frame_t *request,
                                           uint32_t now_ms);
bool companion_u5_lvgl_ui_pin_result(companion_u5_lvgl_ui_t *ui, uint32_t sequence,
                                     companion_uart_pin_status_t status);
bool companion_u5_lvgl_ui_expire_pin(companion_u5_lvgl_ui_t *ui, uint32_t now_ms);
companion_u5_lvgl_request_t companion_u5_lvgl_ui_take_request(companion_u5_lvgl_ui_t *ui,
                                                              bool administrator_authorized);
bool companion_u5_lvgl_ui_confirm_request(companion_u5_lvgl_ui_t *ui,
                                          bool administrator_authorized);
bool companion_u5_lvgl_ui_set_request_result(companion_u5_lvgl_ui_t *ui,
                                             companion_u5_lvgl_request_result_t result);

#endif
