[CmdletBinding()]
param([string]$OutputPath = 'artifacts/u5/host-tests/u5_touch_recovery.exe')

$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$compiler = (Get-Command gcc -ErrorAction Stop).Source
$output = if ([IO.Path]::IsPathRooted($OutputPath)) {
    [IO.Path]::GetFullPath($OutputPath)
} else {
    [IO.Path]::GetFullPath((Join-Path $root $OutputPath))
}
New-Item -ItemType Directory -Force -Path (Split-Path -Parent $output) | Out-Null
& $compiler -std=c11 -Wall -Wextra -Werror ("-I" + (Join-Path $root 'u5\bsp')) `
    (Join-Path $PSScriptRoot 'test_u5_touch_recovery.c') `
    (Join-Path $root 'u5\bsp\u5_touch_recovery.c') -o $output
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& $output
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

$mainSource = Get-Content -Raw -LiteralPath (Join-Path $root 'u5\target\Core\Src\main.c')
$projectStart = $mainSource.IndexOf('static void project_local_mpu6050')
$projectEnd = $mainSource.IndexOf('static void project_local_vl53l1x', $projectStart)
if ($projectStart -lt 0 -or $projectEnd -le $projectStart) {
    throw 'MPU6050 projection boundary is not present in the target source.'
}
$projectBody = $mainSource.Substring($projectStart, $projectEnd - $projectStart)
$touchRecoveryGuard = $projectBody.IndexOf('local_touch_recovery_active()')
$busRecoveryGuard = $projectBody.IndexOf('local_i2c1_recovery_active()')
$backendRead = $projectBody.IndexOf('companion_u5_mpu6050_target_backend_read')
if ($touchRecoveryGuard -ge 0 -or $busRecoveryGuard -lt 0 -or $busRecoveryGuard -ge $backendRead) {
    throw 'MPU6050 must remain available during a touch-controller reset and defer only for I2C1 bus recovery.'
}

$serviceStart = $mainSource.IndexOf('static void service_local_touch_recovery')
$serviceEnd = $mainSource.IndexOf('/* USER CODE END PV */', $serviceStart)
if ($serviceStart -lt 0 -or $serviceEnd -le $serviceStart) {
    throw 'Touch recovery service boundary is not present in the target source.'
}
$serviceBody = $mainSource.Substring($serviceStart, $serviceEnd - $serviceStart)
if ($serviceBody -match 'xSemaphoreTake\(g_i2c1_mutex' -or
    $serviceBody -match 'g_touch_recovery_bus_owned') {
    throw 'Resetting the FT6336 slave must not monopolize I2C1 during reset-low and settle waits.'
}

$requestStart = $mainSource.IndexOf('static bool request_local_touch_recovery')
$requestEnd = -1
if ($requestStart -ge 0) {
    $requestEnd = $mainSource.IndexOf('static companion_u5_touch_recovery_action_t step_local_touch_recovery', $requestStart)
}
if ($requestStart -lt 0 -or $requestEnd -le $requestStart) {
    throw 'Touch recovery request must return whether it was accepted.'
}
$requestBody = $mainSource.Substring($requestStart, $requestEnd - $requestStart)
if ($requestBody -notmatch 'return accepted;') {
    throw 'Touch recovery request must report rejection while another recovery owns I2C1.'
}
$callbackStart = $mainSource.IndexOf('static bool recover_local_touch_controller')
$callbackEnd = $mainSource.IndexOf('static bool write_local_mpu6050_register', $callbackStart)
if ($callbackStart -lt 0 -or $callbackEnd -le $callbackStart) {
    throw 'Touch recovery callback boundary is not present in the target source.'
}
$callbackBody = $mainSource.Substring($callbackStart, $callbackEnd - $callbackStart)
if ($callbackBody -notmatch 'return request_local_touch_recovery\(\);' -or
    $callbackBody -match 'return true;') {
    throw 'FT6336 recovery callback must report only an accepted runtime recovery request.'
}
if ($mainSource -notmatch 'pre_scheduler_delay_ms\(COMPANION_U5_TOUCH_RESET_SETTLE_MS\);' -or
    $mainSource -notmatch 'companion_u5_touch_recovery_init\(&g_touch_recovery, 10U,\s*COMPANION_U5_TOUCH_RESET_SETTLE_MS\);') {
    throw 'Startup and runtime FT6336 reset paths must both honor the datasheet 300-ms settle interval.'
}
exit 0
