$ErrorActionPreference = 'Stop'
$mainPath = Join-Path $PSScriptRoot '..\target\Core\Src\main.c'
$main = Get-Content -Raw -LiteralPath $mainPath

$getTickStart = $main.IndexOf('uint32_t HAL_GetTick(void)')
if ($getTickStart -lt 0) {
    throw 'U5 target must provide the HAL tick override used by bounded peripheral waits.'
}
$getTickEnd = $main.IndexOf('static void pre_scheduler_delay_ms', $getTickStart)
if ($getTickEnd -le $getTickStart) {
    throw 'U5 HAL tick implementation boundary could not be located.'
}
$getTick = $main.Substring($getTickStart, $getTickEnd - $getTickStart)
if ($getTick -match 'DWT->CYCCNT\s*/') {
    throw 'U5 HAL tick must not derive milliseconds directly from the wrapping DWT cycle counter.'
}
if ($getTick -notmatch 'g_u5_freertos_scheduler_ready' -or
    $getTick -notmatch 'xTaskGetTickCount' -or
    $getTick -notmatch 'uwTick') {
    throw 'U5 HAL tick must use HAL tick before the scheduler and FreeRTOS tick after it starts.'
}

$lcdResetStart = $main.IndexOf('g_u5_boot_stage = 110U;')
$lcdInitStart = $main.IndexOf('g_u5_boot_stage = 120U;', $lcdResetStart)
if ($lcdResetStart -lt 0 -or $lcdInitStart -le $lcdResetStart) {
    throw 'U5 LCD pre-scheduler reset boundary could not be located.'
}
$lcdReset = $main.Substring($lcdResetStart, $lcdInitStart - $lcdResetStart)
if ($lcdReset -match 'HAL_Delay\(') {
    throw 'U5 LCD pre-scheduler reset must not wait on the HAL tick.'
}
foreach ($delay in @(1, 80, 100)) {
    if ($lcdReset -notmatch ("pre_scheduler_delay_ms\({0}U\)" -f $delay)) {
        throw "U5 LCD pre-scheduler reset is missing bounded ${delay} ms delay."
    }
}

Write-Output 'U5 monotonic timebase contract passed.'
