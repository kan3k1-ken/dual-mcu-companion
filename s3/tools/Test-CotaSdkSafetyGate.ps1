[CmdletBinding()]
param([string]$LogPath, [switch]$UsbBoardOnly)

$ErrorActionPreference = 'Stop'
$projectRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
if ([string]::IsNullOrWhiteSpace($LogPath)) {
    $LogPath = Join-Path $projectRoot 'artifacts/s3/cota-sdk-safety-gate-20261003/focused.log'
}
$LogPath = [IO.Path]::GetFullPath($LogPath)
$outputRoot = Split-Path -Parent $LogPath
New-Item -ItemType Directory -Force -Path $outputRoot | Out-Null
$compiler = (Get-Command clang -ErrorAction Stop).Source
$main = Get-Content -LiteralPath (Join-Path $projectRoot 's3/target/main.c') -Raw
$lines = [Collections.Generic.List[string]]::new()

foreach ($function in @(
    @{ Name = 's3_ota_target_gate'; File = 'sdk-gate.inc' },
    @{ Name = 's3_ota_target_read_facts'; File = 'deployment-reader.inc' },
    @{ Name = 'cota_u5_health_try_poll'; File = 'peer-health-poll.inc' },
    @{ Name = 'cota_power_ready_try_commit'; File = 'power-ready.inc' }
)) {
    $match = [regex]::Match($main, '(?ms)^static (?:bool|void|companion_s3_ota_target_gate_t)\s+' + $function.Name + '\s*\([^;{]*\)\s*\{.*?^\}')
    if (-not $match.Success) { throw "Actual target callback missing: $($function.Name)" }
    [IO.File]::WriteAllText((Join-Path $outputRoot $function.File),
        $match.Value + "`n", [Text.UTF8Encoding]::new($false))
}
$previousPosition = -1
foreach ($call in @('cota_install_try_commit(now_ms);', 'cota_s3_stage_try_start();',
                    'cota_s3_stage_try_poll();', 'cota_power_ready_try_commit(now_ms);',
                    'cota_s3_activation_try_commit(now_ms);')) {
    $position = $main.LastIndexOf($call, [StringComparison]::Ordinal)
    if ($position -le $previousPosition) { throw 'Main-loop OTA must install, stage, then POWER_READY and activate' }
    $previousPosition = $position
}
foreach ($name in @('cota_s3_stage_try_start', 'cota_s3_activation_try_commit')) {
    $body = [regex]::Match($main, '(?ms)^static void\s+' + $name + '\s*\([^;{]*\)\s*\{.*?^\}').Value
    if ($body -notmatch 's3_ota_target_read_facts\(NULL,\s*&deployment\)' -or
        $body -notmatch '\.physical_binding_verified\s*=\s*deployment\.physical_binding_released\s*&&\s*deployment\.secure_boot_facts_verified\s*&&\s*deployment\.flash_encryption_facts_verified') {
        throw "Phase must use all independent target deployment facts: $name"
    }
}
$backend = Get-Content -LiteralPath (Join-Path $projectRoot 's3/target/ota_target_backend.c') -Raw
if ([regex]::Matches($backend, 'stage_gate\(b\)').Count -ne 4 -or
    $backend -notmatch '(?s)stage_step\(.*?gate = stage_gate\(b\);\s*if \(!gate.accepted\)\s*\{\s*return gate;\s*\}.*?esp_ota_end' -or
    $backend -notmatch '(?s)if \(b->state == COMPANION_S3_OTA_TARGET_WRITING\).*?stage_gate\(b\);\s*if \(!gate.accepted\)\s*\{\s*return gate;\s*\}\s*if \(esp_ota_write' -or
    $backend -notmatch '(?s)stage_gate\(b\);\s*if \(!gate.accepted\)\s*\{\s*return gate;\s*\}\s*if \(esp_ota_begin' -or
    $backend -notmatch '(?s)gate_result\(b->gate\(b->context, true\)\);\s*if \(!gate.accepted\)\s*\{\s*return gate;\s*\}\s*if \(esp_ota_set_boot_partition') {
    throw 'SDK begin/write/end/activation must retain fresh gate calls'
}
$lines.Add('PASS: real phase deployment wiring and SDK begin/every-write/end/boot-selection gate sites')
$lines.Add('PASS: actual main-loop staging precedes POWER_READY and activation')
$lines.Add('SCOPE: actual callbacks compiled; owner/security/deployment inputs mocked; no hardware or physical acceptance')
$executable = Join-Path $outputRoot 'test_s3_cota_sdk_safety_gate.exe'
$arguments = @('-std=c11', '-Wall', '-Wextra', '-Wpedantic', '-Werror',
    '-I', $outputRoot,
    '-I', (Join-Path $projectRoot 's3/tests/host/stubs/cota_sdk_safety'),
    '-I', (Join-Path $projectRoot 's3/tests/host/stubs/cota_partition_identity'),
    '-I', (Join-Path $projectRoot 's3/tests/host/stubs'),
    '-I', (Join-Path $projectRoot 's3/app'),
    '-I', (Join-Path $projectRoot 's3/target'),
    '-I', (Join-Path $projectRoot 'contracts'),
    (Join-Path $projectRoot 's3/tests/host/test_s3_cota_sdk_safety_gate.c'),
    (Join-Path $projectRoot 's3/app/s3_cota_coordinator_phase_binding.c'),
    (Join-Path $projectRoot 's3/app/joint_ota_coordinator.c'), '-o', $executable)
$lines.Add('RUN: clang C11 actual SDK callback regression')
$arguments += '-DCOMPANION_COTA_USB_BOARD_ONLY=' + $(if ($UsbBoardOnly) { '1' } else { '0' })
foreach ($line in @(& $compiler @arguments 2>&1)) { $lines.Add([string]$line) }
$code = $LASTEXITCODE
if ($code -eq 0) {
    foreach ($line in @(& $executable 2>&1)) { $lines.Add([string]$line) }
    $code = $LASTEXITCODE
}
$lines.Add("EXIT: $code")
$lines | Set-Content -LiteralPath $LogPath -Encoding utf8
$lines | Write-Output
exit $code
