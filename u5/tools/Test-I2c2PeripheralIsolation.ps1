[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$main = Get-Content -Raw -LiteralPath (Join-Path $root 'u5\target\Core\Src\main.c')
$start = $main.IndexOf('static bool run_u5_runtime_task')
$end = $main.IndexOf('static void refresh_local_touch', $start)

if ($start -lt 0 -or $end -le $start) {
    throw 'Runtime task boundary is not present in the target source.'
}

$body = $main.Substring($start, $end - $start)
$tofBoot = $body.IndexOf('companion_u5_vl53l1x_target_boot')
$pcaProbe = $body.IndexOf('companion_u5_quadruped_runtime_attach_pca9685_hardware')
if ($tofBoot -lt 0 -or $pcaProbe -lt 0 -or $tofBoot -ge $pcaProbe) {
    throw 'The connected ToF must boot before probing an optional absent PCA9685 on shared I2C2.'
}
if ($body -notmatch '!\s*COMPANION_COTA_USB_BOARD_ONLY\s*&&\s*!g_u5_vl53l1x_boot_attempted') {
    throw 'USB-board-only qualification must skip VL53L1X boot just like PCA9685 and power ADC.'
}

$projStart = $main.IndexOf('static void project_local_vl53l1x')
$projEnd = $main.IndexOf('static void refresh_local_touch', $projStart)
if ($projStart -lt 0 -or $projEnd -le $projStart) {
    throw 'project_local_vl53l1x boundary is not present in the target source.'
}
$projBody = $main.Substring($projStart, $projEnd - $projStart)
$desktopGuard = $projBody.IndexOf('#if COMPANION_U5_USB_DESKTOP_TOF == 1')
$usbGuard = $projBody.IndexOf('#elif COMPANION_COTA_USB_BOARD_ONLY == 1')
$normalGuard = $projBody.IndexOf('#else')
$ensureActive = $projBody.IndexOf('companion_u5_vl53l1x_target_ensure_active')
if ($desktopGuard -lt 0 -or $usbGuard -le $desktopGuard -or
    $normalGuard -le $usbGuard -or $ensureActive -le $normalGuard) {
    throw 'The normal ToF bus owner must not be used by either USB profile.'
}
$desktopProjector = $projBody.Substring($desktopGuard, $usbGuard - $desktopGuard)
if ($desktopProjector -notmatch 'companion_u5_tof_sample_cache_project' -or
    $desktopProjector -match 'companion_u5_vl53l1x_target_|HAL_I2C') {
    throw 'The USB desktop runtime must project fresh cached samples without bus operations.'
}
$persistenceStart = $main.IndexOf('static bool run_u5_fault_persistence_task')
$persistenceEnd = $main.IndexOf('/* USER CODE END 0 */', $persistenceStart)
$persistenceTask = $main.Substring($persistenceStart, $persistenceEnd - $persistenceStart)
if ($persistenceTask -notmatch '(?s)#if COMPANION_U5_USB_DESKTOP_TOF == 1\s+service_usb_desktop_tof\(now_ms\);\s+#endif' -or
    [regex]::Matches($main, 'service_usb_desktop_tof\s*\(').Count -ne 2) {
    throw 'Only the existing low-priority task may service USB desktop ToF.'
}
$serviceStart = $main.IndexOf('static void service_usb_desktop_tof')
$service = $main.Substring($serviceStart, $projStart - $serviceStart)
$publish = $service.IndexOf('taskENTER_CRITICAL()')
if ($publish -lt 0 -or $service.Substring($publish) -match 'companion_u5_vl53l1x_target_(poll|ensure_active)' -or
    $service.Substring($publish) -notmatch 'companion_u5_tof_sample_cache_invalidate') {
    throw 'Only bounded sample publication and invalidation may run inside the USB desktop critical section.'
}

Write-Output 'PASS: USB maintenance skips ToF; USB desktop uses low-priority I2C and a fresh cached sample; normal ToF boots before PCA9685'
