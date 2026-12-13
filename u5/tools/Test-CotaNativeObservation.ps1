[CmdletBinding()]
param([string]$LogPath)
$ErrorActionPreference='Stop'
$board=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$root=Split-Path -Parent $board
$taskId='u5-cota-native-observation-20261011'
$task=Get-Content (Join-Path $root ".codex/workspaces/u5/tasks/$taskId.json") -Raw | ConvertFrom-Json
if($env:EMBEDDED_TASK_ID -cne $taskId -or $task.status -cne 'in-progress'){throw 'Exact observation task required'}
$mainPath=Join-Path $board 'target/Core/Src/main.c'
$baseline=(& git -C $board show ($task.sourceBinding.startCommit+':target/Core/Src/main.c')) -join "`n"
if($LASTEXITCODE -ne 0){throw 'Recorded source baseline unavailable'}
$current=(Get-Content $mainPath -Raw).Replace("`r`n","`n").TrimEnd("`n")
$pattern='(?ms)/\* USER CODE BEGIN (?<region>[^\r\n]+?) \*/.*?/\* USER CODE END \k<region> \*/'
if([regex]::Replace($baseline.TrimEnd("`n"),$pattern,'') -cne [regex]::Replace($current,$pattern,'')){
  throw 'Generated template outside USER CODE changed'
}
if($current -notmatch 'atomic_store_explicit\(&g_cota_commission_observation_ready, true, memory_order_release\)' -or
   $current -notmatch 'atomic_load_explicit\(&g_cota_commission_observation_ready, memory_order_acquire\)'){
  throw 'Immutable cross-task observation publication missing'
}
$output=Join-Path $board 'target/artifacts/host-tools/test_cota_native_observation.exe'
$compiler=(Get-Command clang -ErrorAction Stop).Source
$args=@('-std=c11','-O2','-Wall','-Wextra','-Werror','-I',(Join-Path $board 'rtos'),
  '-I',(Join-Path $board 'app'),'-I',(Join-Path $board 'bsp'))
$sources=@('tests/host/test_u5_ui_deadline_trace.c','app/u5_runtime_telemetry.c',
  'app/u5_actuator_task.c','app/u5_servo_load_model.c','app/u5_actuator_runtime.c','app/u5_servo_pwm.c',
  'app/u5_servo_pwm_scheduler.c','app/u5_movement_fault_model.c','app/u5_tof_motion_guard.c',
  'app/u5_attitude_compensation.c','app/u5_pca9685_scheduler_bridge.c','app/u5_pca9685_target_adapter.c',
  'app/u5_pca9685_servo_protocol.c','app/u5_servo_output_safety.c','app/u5_servo_calibration.c','bsp/u5_i2c_owner.c')
$args+=@($sources | ForEach-Object {Join-Path $board $_})
$lines=@(& $compiler @args -o $output 2>&1)
if($LASTEXITCODE -ne 0){throw ($lines -join "`n")}
$lines+=@(& $output 2>&1)
if($LASTEXITCODE -ne 0){throw ($lines -join "`n")}
$lines+='PASS unchanged generated template and immutable existing-owner publication'
if($LogPath){$lines | Set-Content -LiteralPath $LogPath -Encoding utf8}
$lines | Write-Output
