#include "u5_runtime_telemetry_tx.h"

#include <stdio.h>
#include <string.h>

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            (void)fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                          \
            return 1;                                                                              \
        }                                                                                          \
    } while (0)

bool companion_u5_actuator_task_get_metrics(const companion_u5_actuator_task_t *task,
                                            companion_u5_actuator_task_metrics_t *metrics) {
    (void)task;
    (void)metrics;
    return false;
}

int main(void) {
    companion_u5_runtime_telemetry_tx_t tx;
    companion_u5_runtime_telemetry_tx_counters_t counters = {0};
    companion_u5_runtime_telemetry_snapshot_t snapshot = {0};
    companion_u5_runtime_telemetry_snapshot_t outgoing;
    char line[COMPANION_U5_RUNTIME_TELEMETRY_LINE_CAPACITY];

    companion_u5_runtime_telemetry_tx_init(&tx);
    companion_u5_runtime_telemetry_tx_get_counters(&tx, &counters);
    CHECK(counters.start_attempts == 0U && counters.start_failures == 0U &&
          counters.completions == 0U && counters.hal_errors == 0U);

    CHECK(companion_u5_runtime_telemetry_tx_offer(&tx, &snapshot, &outgoing));
    companion_u5_runtime_telemetry_tx_record_start(&tx, true);
    companion_u5_runtime_telemetry_tx_complete(&tx);
    CHECK(companion_u5_runtime_telemetry_tx_offer(&tx, &snapshot, &outgoing));
    companion_u5_runtime_telemetry_tx_record_start(&tx, false);
    companion_u5_runtime_telemetry_tx_record_hal_error(&tx);
    companion_u5_runtime_telemetry_tx_abort(&tx);
    companion_u5_runtime_telemetry_tx_get_counters(&tx, &counters);
    CHECK(counters.start_attempts == 2U && counters.start_failures == 1U &&
          counters.completions == 1U && counters.hal_errors == 1U);

    snapshot.telemetry_tx_start_attempts = counters.start_attempts;
    snapshot.telemetry_tx_start_failures = counters.start_failures;
    snapshot.telemetry_tx_completions = counters.completions;
    snapshot.telemetry_tx_hal_errors = counters.hal_errors;
    CHECK(companion_u5_runtime_telemetry_format(&snapshot, line, sizeof(line)) > 0U);
    CHECK(strstr(line, "\"telemetry_tx_start_attempts\":2") != NULL);
    CHECK(strstr(line, "\"telemetry_tx_start_failures\":1") != NULL);
    CHECK(strstr(line, "\"telemetry_tx_completions\":1") != NULL);
    CHECK(strstr(line, "\"telemetry_tx_hal_errors\":1") != NULL);

    (void)memset(&snapshot, 0xFF, sizeof(snapshot));
    size_t maximum_length = companion_u5_runtime_telemetry_format(&snapshot, line, sizeof(line));
    CHECK(maximum_length > 0U && maximum_length < sizeof(line));
    CHECK(strstr(line, "\"telemetry_tx_hal_errors\":4294967295") != NULL);
    CHECK(companion_u5_runtime_telemetry_format(&snapshot, line, maximum_length) == 0U);
    CHECK(companion_u5_runtime_telemetry_format(&snapshot, line, maximum_length + 1U) ==
          maximum_length);
    (void)printf("U5 telemetry TX diagnostics: PASS; maximum JSONL=%zu capacity=%u\n",
                 maximum_length, (unsigned int)sizeof(line));
    return 0;
}
