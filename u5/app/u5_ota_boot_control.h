#ifndef COMPANION_U5_OTA_BOOT_CONTROL_H
#define COMPANION_U5_OTA_BOOT_CONTROL_H

#include <stdbool.h>
#include <stdint.h>

#define COMPANION_U5_OTA_CONFIRM_HEALTH_WINDOW_MS UINT32_C(60000)
#define COMPANION_U5_OTA_CONFIRM_MAX_GAP_MS UINT32_C(2000)
#define COMPANION_U5_OTA_JOINT_DECISION_BYTES 264U
#define COMPANION_U5_OTA_LINK_SESSION_BYTES 16U
#define COMPANION_U5_OTA_IMAGE_HASH_BYTES 32U

typedef bool (*companion_u5_ota_confirm_image_fn)(void *context);

typedef struct {
    bool stable_power;
    /* Aggregate pair health: scheduler/watchdog, motion safety, UI/persistence
     * and all previously available peripherals, independently observed. */
    bool runtime_healthy;
    bool link_healthy;
    bool pair_compatible;
} companion_u5_ota_boot_health_t;

/* Trusted local observations, timestamped on U5's monotonic clock. */
typedef struct {
    companion_u5_ota_boot_health_t health;
    uint32_t observed_at_ms;
    uint32_t peer_observed_at_ms;
    uint8_t session[COMPANION_U5_OTA_LINK_SESSION_BYTES];
    uint8_t running_hashes[2][COMPANION_U5_OTA_IMAGE_HASH_BYTES];
    uint32_t running_counters[2];
    uint8_t peer_decision[COMPANION_U5_OTA_JOINT_DECISION_BYTES];
    bool peer_decision_durable;
    bool peer_confirmed;
    bool local_candidate;
    bool local_confirmed;
} companion_u5_ota_joint_snapshot_t;

typedef enum {
    COMPANION_U5_OTA_DECISION_ERROR = 0,
    COMPANION_U5_OTA_DECISION_EMPTY,
    COMPANION_U5_OTA_DECISION_PRESENT,
} companion_u5_ota_decision_read_t;

typedef struct {
    bool (*snapshot)(void *context, companion_u5_ota_joint_snapshot_t *snapshot);
    uint32_t (*now_ms)(void *context);
    companion_u5_ota_decision_read_t (*read_decision)(void *context, uint8_t *body);
    bool (*write_decision)(void *context, const uint8_t *body);
    companion_u5_ota_confirm_image_fn confirm_image;
    void *context;
} companion_u5_ota_joint_io_t;

typedef enum {
    COMPANION_U5_OTA_CONFIRM_UNINITIALIZED = 0,
    COMPANION_U5_OTA_CONFIRM_WAITING,
    COMPANION_U5_OTA_CONFIRM_DECIDED,
    COMPANION_U5_OTA_CONFIRM_DONE,
    COMPANION_U5_OTA_CONFIRM_FAULT,
} companion_u5_ota_confirm_state_t;

typedef struct {
    companion_u5_ota_joint_io_t io;
    uint8_t decision[COMPANION_U5_OTA_JOINT_DECISION_BYTES];
    uint8_t session[COMPANION_U5_OTA_LINK_SESSION_BYTES];
    uint32_t healthy_since_ms;
    uint32_t last_observation_ms;
    uint32_t last_local_sample_ms;
    uint32_t last_peer_sample_ms;
    bool healthy_window_active;
    companion_u5_ota_confirm_state_t state;
} companion_u5_ota_boot_control_t;

/* Single serialized owner. Admission must independently verify the full COTA
 * before supplying this canonical CJD1 body. IO must read actual local/peer boot
 * facts and durable records; a transport ACK or phone flag is not such evidence.
 * Record callbacks transfer exactly JOINT_DECISION_BYTES and fail closed on
 * corrupt/missing redundant history. EMPTY means proven unused storage only. */
bool companion_u5_ota_boot_control_init(companion_u5_ota_boot_control_t *control,
                                        const uint8_t *admitted_decision, const uint8_t *session,
                                        const companion_u5_ota_joint_io_t *io);

/* True means the health window is ready (or this controller confirmed already).
 * Poll never writes a decision or confirms an image. */
bool companion_u5_ota_boot_control_poll(companion_u5_ota_boot_control_t *control);
bool companion_u5_ota_boot_control_prepare(companion_u5_ota_boot_control_t *control,
                                           const uint8_t *proposed_decision);
bool companion_u5_ota_boot_control_confirm(companion_u5_ota_boot_control_t *control);

#endif
