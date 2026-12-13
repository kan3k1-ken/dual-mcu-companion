#ifndef COMPANION_U5_COTA_HEALTH_TARGET_H
#define COMPANION_U5_COTA_HEALTH_TARGET_H

#include "u5_cota_health.h"
#include "u5_cota_snapshot.h"

#include <stdbool.h>
#include <stdint.h>

#define COMPANION_U5_COTA_HEALTH_TARGET_MAX_AGE_MS COMPANION_U5_COTA_HEALTH_MAX_OBSERVATION_AGE_MS

/* The target adapter keeps the application-facing watchdog enum out of the
 * shared COTA app layer while retaining the exact state values used by U5. */
#define COMPANION_U5_COTA_HEALTH_TARGET_WATCHDOG_RUNNING 4U
#define COMPANION_U5_COTA_HEALTH_TARGET_WATCHDOG_FAILED 5U

typedef struct {
    uint32_t observed_at_ms;
    uint32_t admission_transaction;
    uint32_t sensor_sample_at_ms;
    uint32_t ui_service_at_ms;
    uint32_t watchdog_service_at_ms;
    uint32_t persistence_service_at_ms;
    uint32_t scheduler_ready;
    uint32_t scheduler_deadline_misses;
    uint32_t ui_deadline_misses;
    uint32_t runtime_fault;
    uint32_t watchdog_started;
    uint32_t watchdog_state;
    uint32_t watchdog_failure_state;
    uint32_t watchdog_starvations;
    uint32_t link_present;
    uint32_t link_verified;
    uint32_t link_received_at_ms;
    /* Current target-owned UART/DMA state, independent of a HEALTH request. */
    uint32_t link_transport_ready;
    uint32_t power_valid;
    uint32_t power_nominal;
    uint32_t power_high_load_allowed;
    uint32_t power_sample_at_ms;
    uint32_t motion_binding_ready;
    uint32_t motion_active;
    uint32_t motion_authorized;
    /* Target-owned output safety callback bound, disable succeeded, no fault,
     * output disabled. This is inhibition, not actuator qualification. */
    uint32_t motion_output_inhibited;
    uint32_t movement_fault;
    uint32_t motion_sensor_valid;
    uint32_t motion_link_valid;
    uint32_t motion_power_valid;
    uint32_t ui_ready;
    uint32_t ui_fault;
    uint32_t lcd_init_complete;
    uint32_t lcd_backlight_enabled;
    uint32_t lcd_dma_errors;
    uint32_t lcd_spi_error;
    uint32_t persistence_ready;
    uint32_t persistence_fault;
    uint32_t peripheral_available_mask;
    uint32_t peripheral_healthy_mask;
} companion_u5_cota_health_facts_t;

typedef bool (*companion_u5_cota_health_facts_read_fn)(void *context, uint32_t now_ms,
                                                       companion_u5_cota_health_facts_t *facts);
typedef bool (*companion_u5_cota_health_snapshot_read_fn)(void *context, uint32_t transaction,
                                                          uint32_t now_ms,
                                                          companion_u5_cota_snapshot_t *snapshot);

typedef struct {
    companion_u5_cota_health_facts_read_fn read_facts;
    companion_u5_cota_health_snapshot_read_fn read_snapshot;
    void *context;
    void *snapshot_context;
    uint32_t maximum_age_ms;
    /* Optional one-hot S3 UART peripheral bit. A matched reverse SNAPSHOT
     * proves this link's liveness without clearing other peripheral faults. */
    uint32_t matched_link_peripheral_bit;
} companion_u5_cota_health_target_config_t;

typedef struct {
    companion_u5_cota_health_target_config_t config;
    uint32_t peripheral_baseline_mask;
    uint32_t baseline_transaction;
    uint32_t last_runtime_deadline_misses;
    uint32_t last_ui_deadline_misses;
    bool initialized;
    bool pretrial_observed;
    bool baseline_frozen;
    bool baseline_persisted;
} companion_u5_cota_health_target_t;

/* Initialization only records callbacks; it performs no hardware or storage I/O. */
bool companion_u5_cota_health_target_init(companion_u5_cota_health_target_t *target,
                                          const companion_u5_cota_health_target_config_t *config);

/* Accumulate pre-admission availability. The admission owner persists that
 * mask with its exact transaction before a candidate reboot can use it. */
bool companion_u5_cota_health_target_observe_baseline(companion_u5_cota_health_target_t *target,
                                                      uint32_t now_ms);
bool companion_u5_cota_health_target_pretrial_baseline(const void *context, uint32_t *mask);
bool companion_u5_cota_health_target_restore_baseline(companion_u5_cota_health_target_t *target,
                                                      uint32_t transaction, uint32_t mask);

/* Runtime callback used by the serialized COTA owner. */
bool companion_u5_cota_health_target_read(void *context, uint32_t transaction, uint32_t now_ms,
                                          companion_u5_cota_health_t *health);
/* DECIDE-only local health observation. The caller must supply the original
 * RX time of an exact same-session reverse SNAPSHOT matched by the sole COTA
 * UART owner. This substitutes only the link fact while the target transport
 * remains healthy; all other facts come from the target provider and the
 * durable peripheral baseline. */
bool companion_u5_cota_health_target_read_with_matched_snapshot(void *context, uint32_t transaction,
                                                                uint32_t now_ms,
                                                                uint32_t received_at_ms,
                                                                companion_u5_cota_health_t *health);

#endif
