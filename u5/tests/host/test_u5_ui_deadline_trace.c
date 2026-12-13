#include "u5_ui_deadline_trace.h"
#include "u5_runtime_telemetry.h"

#include <stdio.h>
#include <string.h>

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            (void)fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                          \
            return 1;                                                                              \
        }                                                                                          \
    } while (0)

_Static_assert(sizeof(companion_u5_ui_deadline_trace_t) == 28U, "Trace storage must stay bounded");

int main(void) {
    companion_u5_ui_deadline_trace_t trace = {0};
    companion_u5_ui_deadline_trace_t retained;
    companion_u5_runtime_telemetry_snapshot_t snapshot = {0};
    char line[COMPANION_U5_RUNTIME_TELEMETRY_LINE_CAPACITY];
    size_t normal_length;
    size_t maximum_length;

    CHECK(!companion_u5_ui_deadline_trace_record(NULL, 100U, 100U, 102U, 110U, 111U, 10U, 3U));
    CHECK(!companion_u5_ui_deadline_trace_record(&trace, 100U, 100U, 102U, 110U, 111U, 0U, 3U));
    CHECK(!companion_u5_ui_deadline_trace_record(&trace, 100U, 100U, 102U, 108U, 109U, 10U, 3U));
    CHECK(!companion_u5_ui_deadline_trace_record(&trace, 100U, 100U, 102U, 109U, 110U, 10U, 3U));
    CHECK(trace.completed_tick == 0U);
    CHECK(companion_u5_ui_deadline_trace_record(&trace, 100U, 101U, 103U, 110U, 111U, 10U, 3U));
    CHECK(trace.start_tick == 101U && trace.step_ticks == 2U && trace.handler_ticks == 7U);
    CHECK(trace.dma_wait_ms == 3U && trace.release_lateness_ticks == 1U);
    CHECK(trace.work_ticks == 10U && trace.completed_tick == 111U);
    retained = trace;
    CHECK(!companion_u5_ui_deadline_trace_record(&trace, 200U, 200U, 202U, 207U, 209U, 10U, 1U));
    CHECK(memcmp(&trace, &retained, sizeof(trace)) == 0);
    CHECK(companion_u5_ui_deadline_trace_record(&trace, UINT32_MAX - 7U, UINT32_MAX - 6U,
                                                UINT32_MAX - 4U, 1U, 3U, 10U, 4U));
    CHECK(trace.step_ticks == 2U && trace.handler_ticks == 6U && trace.work_ticks == 10U);
    CHECK(trace.release_lateness_ticks == 1U && trace.completed_tick == 3U);
    CHECK(!companion_u5_ui_deadline_trace_record(&trace, UINT32_MAX - 7U, UINT32_MAX - 6U,
                                                 UINT32_MAX - 4U, 1U, 2U, 10U, 4U));
    CHECK(trace.completed_tick == 3U);
    CHECK(companion_u5_ui_deadline_trace_record(&trace, 300U, 299U, 301U, 310U, 311U, 10U, 0U));
    CHECK(trace.release_lateness_ticks == 0U && trace.work_ticks == 12U && trace.dma_wait_ms == 0U);

    snapshot.runtime_deadline_misses = 3U;
    snapshot.ui_deadline_misses = 4U;
    for (uint32_t index = 0U; index < 7U; ++index) {
        snapshot.ui_deadline_trace[index] = index + 1U;
    }
    normal_length = companion_u5_runtime_telemetry_format(&snapshot, line, sizeof(line));
    CHECK(normal_length > 0U && normal_length < sizeof(line));
    CHECK(strstr(line, "\"ui_deadline_trace\":[1,2,3,4,5,6,7]") != NULL);
    CHECK(strstr(line, "\"runtime_deadline_misses\":3,\"ui_deadline_misses\":4") != NULL);
    CHECK(companion_u5_runtime_telemetry_format(&snapshot, line, 2U) == 0U);
    (void)memset(&snapshot, 0xFF, sizeof(snapshot));
    maximum_length = companion_u5_runtime_telemetry_format(&snapshot, line, sizeof(line));
    CHECK(maximum_length > 0U && maximum_length < sizeof(line));
    CHECK(strstr(line, "\"ui_deadline_trace\":[4294967295,4294967295,4294967295,") != NULL);
    CHECK(strstr(line, "u5_cota_maintenance") == NULL);
    snapshot.commissioning.schema = 1U;
    snapshot.timestamp_ms = 5000U;
    size_t maintenance_length =
        companion_u5_runtime_telemetry_format(&snapshot, line, sizeof(line));
    CHECK(maintenance_length > 0U && maintenance_length < 1500U);
    CHECK(strstr(line, "\"event\":\"u5_cota_maintenance\"") != NULL);
    CHECK(strstr(line, "\"uid\":\"ffffffffffffffffffffffff\"") != NULL);
    CHECK(
        strstr(
            line,
            "\"bootHash\":\"ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff\"") !=
        NULL);
    CHECK(strstr(line, "\"native\":[4294967295,4294967295,") != NULL);
    CHECK(strstr(line, "\"source\":[4294967295,4294967295,") != NULL);
    CHECK(companion_u5_runtime_telemetry_format(&snapshot, line, maintenance_length) == 0U);
    CHECK(companion_u5_runtime_telemetry_format(&snapshot, line, maintenance_length + 1U) ==
          maintenance_length);
    CHECK(line[maintenance_length - 1U] == '\n' && line[maintenance_length] == '\0');
    for (uint32_t second = 6U; second < 10U; ++second) {
        snapshot.timestamp_ms = second * 1000U;
        CHECK(companion_u5_runtime_telemetry_format(&snapshot, line, sizeof(line)) > 0U);
        CHECK(strstr(line, "u5_cota_maintenance") == NULL);
    }
    memset(&snapshot.commissioning, 0, sizeof(snapshot.commissioning));
    snapshot.timestamp_ms = 10000U;
    CHECK(companion_u5_runtime_telemetry_format(&snapshot, line, sizeof(line)) > 0U);
    CHECK(strstr(line, "u5_cota_maintenance") == NULL);
    (void)printf("U5 UI deadline trace: PASS; normal=%zu maximum=%zu capacity=%u storage=%zu\n",
                 normal_length, maximum_length, (unsigned int)sizeof(line), sizeof(trace));
    (void)printf("Maintenance slot: PASS; max=%zu observation=%zu no UART buffer growth\n",
                 maintenance_length, sizeof(snapshot.commissioning));
    return 0;
}
