[CmdletBinding()]
param([string]$LogPath)
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$mainPath = Join-Path $root 'u5/target/Core/Src/main.c'
$baseline = (& git -C (Join-Path $root 'u5') show '5a9b97ac64d1f93e425c3a2967629272b7f1639e:target/Core/Src/main.c') -join "`n"
if ($LASTEXITCODE -ne 0) { throw 'Exact recorded baseline is unavailable.' }
$current = (Get-Content -Raw -LiteralPath $mainPath).Replace("`r`n", "`n").TrimEnd("`n")
$baseline = $baseline.TrimEnd("`n")
$regionPattern = '(?ms)/\* USER CODE BEGIN (?<region>[^\r\n]+?) \*/.*?/\* USER CODE END \k<region> \*/'
$beforeRegions = @([regex]::Matches($baseline, $regionPattern))
$afterRegions = @([regex]::Matches($current, $regionPattern))
if ($beforeRegions.Count -ne $afterRegions.Count -or
    [regex]::Replace($baseline, $regionPattern, '') -cne [regex]::Replace($current, $regionPattern, '')) {
    throw 'Generated template outside USER CODE changed.'
}
for ($index = 0; $index -lt $beforeRegions.Count; ++$index) {
    if ($beforeRegions[$index].Groups['region'].Value -cne $afterRegions[$index].Groups['region'].Value -or
        ($beforeRegions[$index].Groups['region'].Value -cne 'PV' -and
         $beforeRegions[$index].Value -cne $afterRegions[$index].Value)) {
        throw 'Only the registered USER CODE PV initializer may change.'
    }
}
$runtime = Get-Content -Raw -LiteralPath (Join-Path $root 'u5/rtos/u5_freertos_runtime.c')
if ($runtime -notmatch 'companion_u5_ui_deadline_trace_record\(' -or
    $runtime -notmatch 'observability->ui_deadline_trace = g_ui_deadline_trace;' -or
    $current -notmatch '\.ui_deadline_trace = \{observability\.ui_deadline_trace\.start_tick') {
    throw 'Last-miss collection/export/binding is missing.'
}
$outputRoot = Join-Path $root 'u5/target/artifacts/host-tools'
New-Item -ItemType Directory -Force -Path $outputRoot | Out-Null
$compiler = (Get-Command clang -ErrorAction Stop).Source
$executable = Join-Path $outputRoot 'test_u5_ui_deadline_trace.exe'
$arguments = @('-std=c11', '-O2', '-Wall', '-Wextra', '-Werror',
    '-I', (Join-Path $root 'u5/rtos'), '-I', (Join-Path $root 'u5/app'),
    '-I', (Join-Path $root 'u5/bsp'))
$output = @('Generated template and non-PV USER CODE regions exactly match verified5a9b97a: PASS',
    'Trace/RTOS/actual formatter binding: PASS',
    ('mainSha256=' + (Get-FileHash -Algorithm SHA256 -LiteralPath $mainPath).Hash.ToLowerInvariant()))
$arguments += @((Join-Path $root 'u5/tests/host/test_u5_ui_deadline_trace.c'),
    (Join-Path $root 'u5/app/u5_runtime_telemetry.c'))
foreach ($source in @('u5/app/u5_actuator_task.c', 'u5/app/u5_servo_load_model.c',
    'u5/app/u5_actuator_runtime.c', 'u5/app/u5_servo_pwm.c',
    'u5/app/u5_servo_pwm_scheduler.c', 'u5/app/u5_movement_fault_model.c',
    'u5/app/u5_tof_motion_guard.c', 'u5/app/u5_attitude_compensation.c',
    'u5/app/u5_pca9685_scheduler_bridge.c', 'u5/app/u5_pca9685_target_adapter.c',
    'u5/app/u5_pca9685_servo_protocol.c', 'u5/app/u5_servo_output_safety.c',
    'u5/app/u5_servo_calibration.c', 'u5/bsp/u5_i2c_owner.c')) {
    $arguments += Join-Path $root $source
}
$output += @(& $compiler @arguments '-o' $executable 2>&1)
$code = $LASTEXITCODE
if ($code -eq 0) { $output += @(& $executable 2>&1); $code = $LASTEXITCODE }
if ($LogPath) { $output | Set-Content -LiteralPath $LogPath -Encoding utf8 }
$output | Write-Output
if ($code -ne 0) { throw "U5 deadline trace actual-source test failed: $code" }
