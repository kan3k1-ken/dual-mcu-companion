[CmdletBinding()]
param([string]$LogPath = 'artifacts/u5/servo-cutoff-result-20261003/focused.log')
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$log = if ([IO.Path]::IsPathRooted($LogPath)) { $LogPath } else { Join-Path $root $LogPath }
$outputRoot = Split-Path -Parent $log
New-Item -ItemType Directory -Path $outputRoot -Force | Out-Null
$compiler = (Get-Command clang -ErrorAction Stop).Source
$executable = Join-Path $outputRoot 'test_u5_servo_cutoff_result.exe'
$sources = @('u5/tests/host/test_u5_servo_cutoff_result.c', 'u5/app/u5_actuator_task.c',
    'u5/app/u5_servo_load_model.c', 'u5/app/u5_servo_pwm_scheduler.c', 'u5/app/u5_servo_pwm.c',
    'u5/app/u5_actuator_runtime.c', 'u5/app/u5_movement_fault_model.c',
    'u5/app/u5_tof_motion_guard.c', 'u5/app/u5_attitude_compensation.c',
    'u5/app/u5_pca9685_scheduler_bridge.c', 'u5/app/u5_pca9685_target_adapter.c',
    'u5/app/u5_pca9685_servo_protocol.c', 'u5/app/u5_servo_output_safety.c',
    'u5/app/u5_servo_calibration.c', 'u5/bsp/u5_i2c_owner.c',
    'u5/app/u5_quadruped_runtime.c', 'u5/app/u5_quadruped_3dof_motion.c',
    'u5/app/u5_leg_kinematics_3dof.c', 'u5/app/u5_foot_trajectory.c', 'u5/app/u5_gait_scheduler.c')
$arguments = @('-std=c11', '-Wall', '-Wextra', '-Wpedantic', '-Werror',
    '-I', (Join-Path $root 'u5/app'), '-I', (Join-Path $root 'u5/bsp')) +
    @($sources | ForEach-Object { Join-Path $root $_ }) + @('-o', $executable)
$lines = @(& $compiler @arguments 2>&1)
$code = $LASTEXITCODE
if ($code -eq 0) {
    $lines += @(& $executable 2>&1)
    $code = $LASTEXITCODE
}
$lines += "EXIT: $code"
$lines | Set-Content -LiteralPath $log -Encoding utf8
$lines | Write-Output
exit $code
