[CmdletBinding()]
param([string]$LogPath, [switch]$UsbBoardOnly)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'Get-CotaHostCryptoArguments.ps1')
$cotaHostCryptoArguments = @(Get-CotaHostCryptoArguments)
$projectRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
if ([string]::IsNullOrWhiteSpace($LogPath)) {
    $LogPath = Join-Path $projectRoot 'artifacts/s3/cota-trial-runtime-20261003/focused.log'
}
$LogPath = [IO.Path]::GetFullPath($LogPath)
$outputRoot = Split-Path -Parent $LogPath
New-Item -ItemType Directory -Force -Path $outputRoot | Out-Null
$lines = [Collections.Generic.List[string]]::new()
$main = Get-Content -LiteralPath (Join-Path $projectRoot 's3/target/main.c') -Raw
foreach ($function in @(
    @{ Name = 'cota_trial_partition_matches'; File = 'trial-partition.inc' },
    @{ Name = 'cota_trial_try_poll'; File = 'trial-poll.inc' },
    @{ Name = 'cota_rollback_peer_phase_poll'; File = 'rollback-phase.inc' },
    @{ Name = 'cota_health_event_fresh'; File = 'health-event.inc' },
    @{ Name = 'cota_local_health_try_poll'; File = 'health-collector.inc' },
    @{ Name = 'cota_local_health_events_fresh'; File = 'health-events-fresh.inc' },
    @{ Name = 'cota_local_healthy'; File = 'health-consumer.inc' },
    @{ Name = 'cota_bytes_nonzero'; File = 'bytes-nonzero.inc' },
    @{ Name = 'cota_joint_storage_ready'; File = 'joint-storage.inc' },
    @{ Name = 'cota_install_session_current'; File = 'install-session.inc' },
    @{ Name = 'cota_durable_admission_current'; File = 'durable-admission.inc' },
    @{ Name = 'cota_image_sender_try_start'; File = 'image-start.inc' },
    @{ Name = 'cota_u5_trial_try_requery'; File = 'trial-requery.inc' },
    @{ Name = 'cota_trial_admission_current'; File = 'trial-admission.inc' },
    @{ Name = 'cota_candidate_snapshot_stage_allowed'; File = 'snapshot-stage.inc' }
)) {
    $match = [regex]::Match($main, '(?ms)^static (?:bool|void)\s+' + $function.Name + '\s*\([^;{]*\)\s*\{.*?^\}')
    if (-not $match.Success) { throw "Missing actual target function $($function.Name)" }
    [IO.File]::WriteAllText((Join-Path $outputRoot $function.File), $match.Value + "`n", [Text.UTF8Encoding]::new($false))
}
$activation = [regex]::Match($main, '(?ms)^static void cota_s3_activation_try_commit\s*\([^;{]*\)\s*\{.*?^\}').Value
if ($activation -match 'companion_joint_ota_step' -or $activation -notmatch 'companion_s3_ota_target_activate') {
    throw 'Boot selection must not count intended reset as a measured candidate boot.'
}
foreach ($name in @('cota_u5_staged_try_commit', 'cota_s3_ready_try_commit', 'cota_u5_trial_try_commit', 'cota_decision_target_facts', 'cota_pair_finalization_read_facts')) {
    $body = [regex]::Match($main, '(?ms)^static (?:void|bool)\s+' + $name + '\s*\([^;{]*\)\s*\{.*?^\}').Value
    if ($body -match '\.(?:s3_healthy|transitional_pair_verified|new_pair_verified)\s*=\s*false' -or
        ($name -ne 'cota_u5_staged_try_commit' -and $body -notmatch 'cota_local_healthy')) {
        throw "Runtime health/pair consumer remains unbound: $name"
    }
}
foreach ($call in @('cota_trial_try_poll();', 'cota_local_health_try_poll(cota_runtime_step_observed_ms);')) {
    if ($main.LastIndexOf($call, [StringComparison]::Ordinal) -lt 0) { throw "Missing loop wiring $call" }
}
$lines.Add('PASS: measured boot is post-restart only; all trial/decision/finalization health consumers bound')
$snapshot = [regex]::Match($main, '(?ms)^static bool cota_snapshot_produce\s*\([^;{]*\)\s*\{.*?^\}').Value
if ($snapshot -notmatch '!cota_candidate_snapshot_stage_allowed\(joint_ota.record.stage\)' -or
    $snapshot -notmatch 'companion_s3_cota_candidate_boot_nvs_record') {
    throw 'Pending candidate snapshots must use the tested recovery-stage guard and durable measured-boot owner.'
}
$compiler = (Get-Command clang -ErrorAction Stop).Source
foreach ($test in @(
    @{ Name = 'runtime_health'; Sources = @('app/s3_cota_runtime_health.c') },
    @{ Name = 'trial_runtime'; Sources = @('app/s3_cota_trial_runtime.c', 'app/joint_ota_coordinator.c', 'app/s3_cota_runtime_health.c',
        'app/s3_cota_u5_rollback_owner.c', 'app/s3_cota_link.c', 'app/s3_cota_session_owner.c',
        'app/s3_cota_snapshot.c', 'app/s3_cota_u5_snapshot_owner.c', 'app/s3_cota_u5_health_owner.c',
        'app/s3_cota_image_sender.c', 'app/s3_cota_u5_trial_owner.c', 'app/s3_cota_admit_owner.c') }
)) {
    $exe = Join-Path $outputRoot ('test_s3_cota_' + $test.Name + '.exe')
    $args = @('-std=c11', '-Wall', '-Wextra', '-Wpedantic', '-Werror', '-I', $outputRoot,
        '-I', (Join-Path $projectRoot 's3/app'), '-I', (Join-Path $projectRoot 's3/target'),
        (Join-Path $projectRoot ('s3/tests/host/test_s3_cota_' + $test.Name + '.c')))
    foreach ($source in $test.Sources) { $args += Join-Path $projectRoot ('s3/' + $source) }
    $args += @('-o', $exe)
    $args += '-DCOMPANION_COTA_USB_BOARD_ONLY=' + $(if ($UsbBoardOnly) { '1' } else { '0' })
    $cryptoForTest = if ($test.Sources -contains 'app/s3_cota_session_owner.c') { $cotaHostCryptoArguments } else { @() }
    $lines.Add('RUN: strict C11 ' + $test.Name)
    foreach ($line in @(& $compiler @args @cryptoForTest 2>&1)) { $lines.Add([string]$line) }
    $code = $LASTEXITCODE
    if ($code -eq 0) { foreach ($line in @(& $exe 2>&1)) { $lines.Add([string]$line) }; $code = $LASTEXITCODE }
    if ($code -ne 0) { break }
}
$lines.Add('SCOPE: actual source; SDK/native verifier, protected storage and peer hardware inputs are mocked; no HIL')
if ($code -eq 0) {
    foreach ($mode in @('release', 'development')) {
        $exe = Join-Path $outputRoot ('test_s3_cota_health_nvs-' + $mode + '.exe')
        $args = @('-std=c11', '-Wall', '-Wextra', '-Wpedantic', '-Werror',
            '-I', (Join-Path $projectRoot 's3/tests/host/stubs/cota_trial_runtime'),
            '-I', (Join-Path $projectRoot 's3/app'), '-I', (Join-Path $projectRoot 's3/target'),
            (Join-Path $projectRoot 's3/tests/host/test_s3_cota_health_nvs.c'),
            (Join-Path $projectRoot 's3/target/s3_cota_health_nvs.c'),
            (Join-Path $projectRoot 's3/app/s3_cota_runtime_health.c'), '-o', $exe)
        if ($mode -eq 'development') { $args += '-DCOTA_HEALTH_NVS_DEVELOPMENT_TEST' }
        $lines.Add('RUN: actual NVS adapter ' + $mode + ' configuration')
        foreach ($line in @(& $compiler @args 2>&1)) { $lines.Add([string]$line) }
        $code = $LASTEXITCODE
        if ($code -eq 0) { foreach ($line in @(& $exe 2>&1)) { $lines.Add([string]$line) }; $code = $LASTEXITCODE }
        if ($code -ne 0) { break }
    }
}
$lines.Add("EXIT: $code")
$lines | Set-Content -LiteralPath $LogPath -Encoding utf8
$lines | Write-Output
exit $code
