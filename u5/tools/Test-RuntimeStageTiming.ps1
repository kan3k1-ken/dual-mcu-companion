[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$main = Get-Content -Raw (Join-Path $root 'u5\target\Core\Src\main.c')
$header = Get-Content -Raw (Join-Path $root 'u5\app\u5_runtime_telemetry.h')
$telemetry = Get-Content -Raw (Join-Path $root 'u5\app\u5_runtime_telemetry.c')

$fields = @(
    'sensor_acquisition_ticks_last',
    'sensor_acquisition_ticks_max',
    'ui_telemetry_ticks_last',
    'ui_telemetry_ticks_max',
    'runtime_release_lateness_ticks_last',
    'runtime_release_lateness_ticks_max',
    'ui_release_lateness_ticks_last',
    'ui_release_lateness_ticks_max',
    'runtime_work_overrun_ticks_last',
    'runtime_work_overrun_ticks_max',
    'ui_work_overrun_ticks_last',
    'ui_work_overrun_ticks_max',
    'lvgl_handler_ticks_last',
    'lvgl_handler_ticks_max',
    'lcd_flush_wait_ticks_last',
    'lcd_flush_wait_ticks_max',
    'lcd_flush_wait_ticks_accum_last',
    'lcd_flush_wait_ticks_accum_max',
    'lcd_flush_wait_ticks_accum_current'
)
foreach ($field in $fields) {
    foreach ($source in @($main, $header, $telemetry)) {
        if ($source -notmatch [regex]::Escape($field)) {
            throw "Missing runtime stage timing field '$field' in the required publication chain."
        }
    }
}
if ($main -notmatch 'record_target_stage_ticks\(' -or
    $main -notmatch 'companion_u5_sensor_acquisition_runtime_step\(' -or
    $main -notmatch 'emit_u5_runtime_telemetry\(') {
    throw 'Target stage timing must bound the existing acquisition and telemetry calls.'
}
$runtime = Get-Content -Raw (Join-Path $root 'u5\rtos\u5_freertos_runtime.c')
if ($runtime -notmatch 'record_work_ticks\(&g_lvgl_handler_ticks_last,' -or
    $runtime -notmatch 'lv_timer_handler\(\)') {
    throw 'LVGL handler timing must wrap the existing owner-task call.'
}
$display = Get-Content -Raw (Join-Path $root 'u5\bsp\u5_lvgl_port.c')
if ($main -notmatch 'g_u5_lcd_flush_wait_ticks_last' -or
    $main -notmatch 'g_u5_lcd_flush_wait_ticks_max' -or
    $main -notmatch 'g_u5_lcd_flush_wait_ticks_accum_last' -or
    $main -notmatch 'g_u5_lcd_flush_wait_ticks_accum_max' -or
    $main -notmatch 'g_u5_lcd_flush_wait_ticks_accum_current' -or
    $display -notmatch 'wait_cb\(' -or
    $display -notmatch 'g_u5_lcd_flush_wait_ticks_accum_last\s*=\s*g_u5_lcd_flush_wait_ticks_accum_current') {
    throw 'Display flush wait timing must be published around the existing LVGL wait callback.'
}
if ($main -match 'xTaskCreate\(' -or $main -match 'pvPortMalloc\(') {
    throw 'Stage timing diagnostics must not add tasks or dynamic allocation.'
}

Write-Output 'PASS: bounded runtime stage timing publication contract'
