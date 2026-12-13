[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$runtime = Get-Content -Raw (Join-Path $root 'u5\rtos\u5_freertos_runtime.c')
$telemetryHeader = Get-Content -Raw (Join-Path $root 'u5\app\u5_runtime_telemetry.h')
$telemetry = Get-Content -Raw (Join-Path $root 'u5\app\u5_runtime_telemetry.c')
$main = Get-Content -Raw (Join-Path $root 'u5\target\Core\Src\main.c')
$targetWatchdog = Get-Content -Raw (Join-Path $root 'u5\target\u5_task_watchdog_target.c')

$fields = @(
    'persistence_stack_min_free_words',
    'runtime_work_ticks_last',
    'runtime_work_ticks_max',
    'ui_work_ticks_last',
    'ui_work_ticks_max'
)

foreach ($field in $fields) {
    foreach ($source in @($runtime, $telemetryHeader, $telemetry, $main)) {
        if ($source -notmatch [regex]::Escape($field)) {
            throw "Missing execution-telemetry field '$field' in the required publication chain."
        }
    }
}

foreach ($field in @('watchdog_started', 'watchdog_refreshes', 'watchdog_initialization_failures',
                     'watchdog_target_state', 'watchdog_configuration_polls',
                     'watchdog_failure_state')) {
    foreach ($source in @($telemetryHeader, $telemetry, $main)) {
        if ($source -notmatch [regex]::Escape($field)) {
            throw "Missing target-watchdog telemetry field '$field' in the required publication chain."
        }
    }
}
foreach ($field in @('fault_persistence_attempts', 'fault_persistence_failures',
                     'fault_persistence_ticks_last', 'fault_persistence_ticks_max',
                     'fault_persistence_ui_cycles_last', 'fault_persistence_ui_cycles_max')) {
    foreach ($source in @($telemetryHeader, $telemetry, $main)) {
        if ($source -notmatch [regex]::Escape($field)) {
            throw "Missing fault-persistence timing field '$field' in the publication chain."
        }
    }
}
foreach ($field in @('vl53l1x_model_id', 'vl53l1x_last_failed_model_id',
                     'vl53l1x_failure_operation', 'vl53l1x_hal_failure_status',
                     'vl53l1x_hal_failure_error')) {
    foreach ($source in @($telemetryHeader, $telemetry, $main)) {
        if ($source -notmatch [regex]::Escape($field)) {
            throw "Missing VL53L1X failure diagnostic field '$field' in the publication chain."
        }
    }
}
if ($targetWatchdog -notmatch 'companion_u5_task_watchdog_target_refresh' -or
    $targetWatchdog -notmatch 'companion_u5_task_watchdog_target_started') {
    throw 'Target watchdog adapter must expose bounded refresh and started-state interfaces.'
}
if ($targetWatchdog -notmatch '#include "stm32u5xx.h"' -or
    $targetWatchdog -match 'HAL_IWDG' -or $targetWatchdog -match '\bwhile\s*\(' -or
    $targetWatchdog -match '\bfor\s*\(') {
    throw 'Target watchdog adapter must use bounded CMSIS register access without HAL or polling loops.'
}
foreach ($token in @('0x5555', '0xCCCC', '0xAAAA', 'IWDG->SR',
                     'maximum_configuration_polls')) {
    if ($targetWatchdog -notmatch [regex]::Escape($token)) {
        throw "Target watchdog adapter is missing required bounded configuration token '$token'."
    }
}
foreach ($token in @('PWR->DBPR', 'PWR_DBPR_DBP', 'RCC->BDCR', 'RCC_BDCR_LSION',
                     'RCC_BDCR_LSIRDY')) {
    if ($targetWatchdog -notmatch [regex]::Escape($token)) {
        throw "Target watchdog adapter is missing required LSI readiness token '$token'."
    }
}
foreach ($source in @($runtime, $telemetryHeader, $telemetry, $main)) {
    if ($source -notmatch [regex]::Escape('watchdog_starvations')) {
        throw "Missing task-watchdog starvation field in the required publication chain."
    }
}

if ($runtime -notmatch 'static void record_work_ticks\(' -or
    $runtime -notmatch 'xTaskGetTickCount\(\)') {
    throw 'Runtime execution duration must be measured with the existing FreeRTOS tick source.'
}
if ($runtime -match 'xTaskCreate\(' -or $runtime -match 'vTaskDelay\(') {
    throw 'Execution telemetry must not add dynamic tasks or delay calls.'
}
if ($telemetry -notmatch '\\"runtime_work_ticks_last\\":%lu' -or
    $telemetry -notmatch '\\"ui_work_ticks_max\\":%lu') {
    throw 'Execution telemetry fields must be emitted in the existing JSONL record.'
}
if ($telemetry -notmatch '\\"watchdog_started\\":%lu' -or
    $telemetry -notmatch '\\"watchdog_starvations\\":%lu' -or
    $telemetry -notmatch '\\"watchdog_failure_state\\":%lu') {
    throw 'Watchdog fields must be emitted in the existing JSONL record.'
}
if ($telemetry -notmatch '\\"fault_persistence_attempts\\":%lu' -or
    $telemetry -notmatch '\\"fault_persistence_ticks_max\\":%lu' -or
    $telemetry -notmatch '\\"fault_persistence_ui_cycles_max\\":%lu') {
    throw 'Fault-persistence timing fields must be emitted in the existing JSONL record.'
}
if ($main -notmatch 'record_target_stage_ticks\(&g_u5_fault_persistence_ticks_last') {
    throw 'Movement-fault persistence must have a distinct bounded target timing measurement.'
}
if ($main -notmatch 'g_u5_fault_persistence_ui_cycles_last') {
    throw 'Movement-fault persistence must record UI cycles during its timing window.'
}
if ($runtime -notmatch 'companion_u5_freertos_runtime_bind_persistence' -or
    $runtime -notmatch 'static void persistence_task\(') {
    throw 'Fault persistence must be owned by a dedicated static low-priority worker.'
}
$runtimeBody = [regex]::Match($main, 'static bool run_u5_runtime_task\([\s\S]*?\n\}').Value
if ([string]::IsNullOrWhiteSpace($runtimeBody) -or
    $runtimeBody -match 'companion_u5_runtime_fault_publish_movement') {
    throw 'The 20-ms runtime task must not synchronously publish movement faults to storage.'
}
$inputBody = [regex]::Match($main, 'static bool read_local_input\([\s\S]*?\n\}').Value
if ([string]::IsNullOrWhiteSpace($inputBody) -or
    $inputBody -match 'companion_u5_runtime_fault_publish_movement|companion_u5_fault_persistence_retry_take_due') {
    throw 'The input acquisition path must not synchronously persist movement faults.'
}
if ($main -notmatch 'companion_u5_freertos_runtime_bind_persistence') {
    throw 'Target startup must bind the dedicated fault-persistence worker.'
}

Write-Output 'PASS: runtime/UI execution telemetry publication contract'
