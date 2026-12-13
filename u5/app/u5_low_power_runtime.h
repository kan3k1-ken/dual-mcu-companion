#ifndef COMPANION_U5_LOW_POWER_RUNTIME_H
#define COMPANION_U5_LOW_POWER_RUNTIME_H
#include <stdbool.h>
#include <stdint.h>
typedef enum {
    COMPANION_U5_POWER_RUNTIME_ACTIVE = 0,
    COMPANION_U5_POWER_RUNTIME_MONITOR,
    COMPANION_U5_POWER_RUNTIME_LOW_POWER_SAMPLE,
    COMPANION_U5_POWER_RUNTIME_WAKE,
    COMPANION_U5_POWER_RUNTIME_CLASSIFY,
    COMPANION_U5_POWER_RUNTIME_ALERT,
    COMPANION_U5_POWER_RUNTIME_RECOVER,
    COMPANION_U5_POWER_RUNTIME_STANDBY
} companion_u5_power_runtime_state_t;
typedef enum {
    COMPANION_U5_WAKE_TIMER = 0,
    COMPANION_U5_WAKE_SENSOR,
    COMPANION_U5_WAKE_COMMUNICATION,
    COMPANION_U5_WAKE_USER
} companion_u5_wake_reason_t;

#define COMPANION_U5_WAKE_SOURCE_MASK(reason) ((uint8_t)(1U << (unsigned)(reason)))
#define COMPANION_U5_WAKE_SOURCE_ALL_MASK ((uint8_t)((1U << 4U) - 1U))
#define COMPANION_U5_WAKE_SOURCE_EXTERNAL_MASK                                                     \
    ((uint8_t)(COMPANION_U5_WAKE_SOURCE_MASK(COMPANION_U5_WAKE_SENSOR) |                           \
               COMPANION_U5_WAKE_SOURCE_MASK(COMPANION_U5_WAKE_COMMUNICATION) |                    \
               COMPANION_U5_WAKE_SOURCE_MASK(COMPANION_U5_WAKE_USER)))

typedef struct {
    bool application_quiescent;
    bool actuator_outputs_safe;
    bool persistence_quiescent;
    uint8_t required_wake_sources;
    uint8_t ready_wake_sources;
} companion_u5_low_power_standby_conditions_t;

typedef struct {
    companion_u5_power_runtime_state_t state;
    uint32_t state_since_ms;
    uint32_t wake_count;
    companion_u5_wake_reason_t last_wake_reason;
    uint8_t standby_wake_sources;
    bool fault_latched;
    bool initialized;
} companion_u5_low_power_runtime_t;
void companion_u5_low_power_runtime_init(companion_u5_low_power_runtime_t *runtime,
                                         uint32_t now_ms);
bool companion_u5_low_power_runtime_enter_monitor(companion_u5_low_power_runtime_t *runtime,
                                                  uint32_t now_ms);
bool companion_u5_low_power_runtime_begin_sample(companion_u5_low_power_runtime_t *runtime,
                                                 uint32_t now_ms);
/* This predicate is software-only; target adapters must supply validated readiness facts. */
bool companion_u5_low_power_standby_eligible(
    const companion_u5_low_power_runtime_t *runtime,
    const companion_u5_low_power_standby_conditions_t *conditions);
bool companion_u5_low_power_runtime_enter_standby(
    companion_u5_low_power_runtime_t *runtime,
    const companion_u5_low_power_standby_conditions_t *conditions, uint32_t now_ms);
bool companion_u5_low_power_runtime_wake(companion_u5_low_power_runtime_t *runtime,
                                         companion_u5_wake_reason_t reason, uint32_t now_ms);
bool companion_u5_low_power_runtime_classify(companion_u5_low_power_runtime_t *runtime, bool alert,
                                             uint32_t now_ms);
bool companion_u5_low_power_runtime_recover(companion_u5_low_power_runtime_t *runtime,
                                            bool successful, uint32_t now_ms);
/* Retry a failed recovery by returning to the monitored low-power path. */
bool companion_u5_low_power_runtime_retry_recovery(companion_u5_low_power_runtime_t *runtime,
                                                   uint32_t now_ms);
#endif
