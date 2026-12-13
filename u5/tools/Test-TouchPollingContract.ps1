[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$main = Get-Content -Raw -LiteralPath (Join-Path $root 'u5\target\Core\Src\main.c')
$interrupts = Get-Content -Raw -LiteralPath (Join-Path $root 'u5\target\Core\Src\companion_stm32u5xx_it.c')
$start = $main.IndexOf('static void refresh_local_touch')
$end = $main.IndexOf('static bool run_u5_ui_task', $start)

if ($start -lt 0 -or $end -le $start) {
    throw 'Touch refresh function boundary is not present in the target source.'
}

$body = $main.Substring($start, $end - $start)
$deadlineGuard = $body.IndexOf('(int32_t)(now_ms - g_touch_next_sample_ms) < 0')
$activityGuard = $body.IndexOf('!g_touch_irq_pending && !g_u5_gesture_input.active')
$idleProbeGuard = $body.IndexOf('(int32_t)(now_ms - g_touch_idle_probe_ms) < 0')
$recoveryGuard = $body.IndexOf('local_touch_recovery_active() || local_i2c1_recovery_active()')
$read = $body.IndexOf('companion_u5_ft6336_read')

if ($deadlineGuard -lt 0 -or $activityGuard -lt 0 -or $idleProbeGuard -lt 0 -or $read -lt 0 -or
    $deadlineGuard -ge $read -or $activityGuard -ge $read -or $idleProbeGuard -ge $read) {
    throw 'Touch sampling must require its deadline plus IRQ/gesture or a bounded idle probe.'
}
if ($recoveryGuard -lt 0 -or $recoveryGuard -ge $read) {
    throw 'Touch polling must defer before reading FT6336 while either I2C1 recovery owns the bus.'
}

$touchReadStart = $main.IndexOf('static bool read_local_touch_registers')
$touchReadEnd = $main.IndexOf('static bool recover_local_touch_controller', $touchReadStart)
if ($touchReadStart -lt 0 -or $touchReadEnd -le $touchReadStart) {
    throw 'Touch register-read boundary is not present in the target source.'
}
$touchReadBody = $main.Substring($touchReadStart, $touchReadEnd - $touchReadStart)
if ($touchReadBody -notmatch 'g_touch_read_deferred = true') {
    throw 'Touch mutex contention and active recovery must be deferred rather than counted as transport failure.'
}
$touchRecoveryGuard = $touchReadBody.IndexOf('local_touch_recovery_active() || local_i2c1_recovery_active()')
$touchMutexTake = $touchReadBody.IndexOf('xSemaphoreTake(g_i2c1_mutex')
if ($touchRecoveryGuard -lt 0 -or $touchMutexTake -lt 0 -or $touchRecoveryGuard -ge $touchMutexTake) {
    throw 'Touch must defer an active recovery before entering any bounded I2C1 mutex wait.'
}
$mpuTimeoutMatch = [regex]::Match(
    $main,
    '#define\s+COMPANION_U5_MPU6050_I2C_TIMEOUT_MS\s+\((\d+)U\)')
$touchWaitMatch = [regex]::Match(
    $main,
    '#define\s+COMPANION_U5_TOUCH_I2C_MUTEX_WAIT_MS\s+\((\d+)U\)')
if (-not $mpuTimeoutMatch.Success -or -not $touchWaitMatch.Success) {
    throw 'Named MPU transaction and touch mutex bounds are required for the I2C1 priority-inheritance contract.'
}
$mpuTimeoutMs = [int]$mpuTimeoutMatch.Groups[1].Value
$touchWaitMs = [int]$touchWaitMatch.Groups[1].Value
if ($touchWaitMs -le $mpuTimeoutMs -or
    $touchReadBody -notmatch 'xSemaphoreTake\(g_i2c1_mutex,\s*pdMS_TO_TICKS\(COMPANION_U5_TOUCH_I2C_MUTEX_WAIT_MS\)\)') {
    throw 'Touch mutex waiting must outlast the bounded MPU HAL transaction so FreeRTOS priority inheritance remains active until release.'
}
$deferred = $body.IndexOf('if (g_touch_read_deferred)')
$failureRollback = $body.IndexOf('companion_u5_ft6336_note_deferred_read(&g_ft6336)')
$failureCounter = $body.IndexOf('++g_u5_touch_transport_failures')
if ($deferred -lt 0 -or $failureRollback -lt $deferred -or $failureCounter -lt 0 -or
    $failureRollback -ge $failureCounter) {
    throw 'A deferred touch read must return before transport-failure accounting and recovery admission.'
}
$busHandoff = $body.IndexOf('if (g_touch_read_bus_recovery_handoff)')
$busFailureRollback = $body.IndexOf('companion_u5_ft6336_note_bus_fault_handoff(&g_ft6336)')
$deviceRecovery = $body.IndexOf('companion_u5_ft6336_needs_recovery(&g_ft6336)')
if ($busHandoff -lt 0 -or $busFailureRollback -lt $busHandoff -or $deviceRecovery -lt 0 -or
    $busFailureRollback -ge $deviceRecovery) {
    throw 'A touch HAL timeout must be handed to I2C1 recovery before FT6336 device-reset admission.'
}

if ($body -notmatch 'g_touch_irq_pending = logical_touch\.pressed \|\| sample\.pressed \|\| g_u5_gesture_input\.active;') {
    throw 'A current idle sample must clear the touch-poll request while preserving pressed and gesture polling.'
}
if ($main -notmatch 'COMPANION_U5_TOUCH_IDLE_CONFIRM_SAMPLES \(2U\)' -or
    $main -notmatch 'COMPANION_U5_TOUCH_IDLE_EDGE_GUARD \(1U\)' -or
    $body -notmatch 'idle_probe && sample\.pressed' -or
    $body -notmatch 'g_touch_idle_candidate_samples') {
    throw 'Idle polling must require two coherent interior frames before opening a touch sequence.'
}
if ($body -notmatch 'g_touch_irq_pending\s*=\s*!idle_probe\s*&&\s*!idle_confirmation\s*&&\s*!g_touch_read_bus_recovery_handoff\s*;') {
    throw 'A touch bus timeout must not be promoted into an IRQ-authorized retry sequence.'
}
if ($body -notmatch 'g_touch_read_bus_recovery_handoff' -or
    $body -notmatch 'g_touch_irq_pending\s*=\s*!idle_probe\s*&&\s*!idle_confirmation\s*&&\s*!g_touch_read_bus_recovery_handoff\s*;') {
    throw 'A touch bus timeout must return to bounded discovery instead of continuously retrying the IRQ path.'
}
if ($interrupts -notmatch 'void EXTI5_IRQHandler\(void\)\s*\{\s*HAL_GPIO_EXTI_IRQHandler\(GPIO_PIN_5\);\s*\}' -or
    $main -notmatch 'void HAL_GPIO_EXTI_Falling_Callback\(uint16_t gpio_pin\)') {
    throw 'PB5 must enter through EXTI5_IRQHandler and the STM32U5 HAL falling-edge callback used by GPIO_MODE_IT_FALLING.'
}
if ($main -match 'void HAL_GPIO_EXTI_Callback\(uint16_t gpio_pin\)') {
    throw 'The generic EXTI callback is not invoked by the STM32U5 falling-edge HAL path and must not be used for PB5.'
}

Write-Output 'PASS: IRQ is preferred and bounded idle polling filters boundary and isolated phantom frames'
