[CmdletBinding()]
param([string]$LogPath, [switch]$UsbBoardOnly)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'Get-CotaHostCryptoArguments.ps1')
$cotaHostCryptoArguments = @(Get-CotaHostCryptoArguments)
$projectRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
if ([string]::IsNullOrWhiteSpace($LogPath)) {
    $LogPath = Join-Path $projectRoot 'artifacts/s3/cota-paired-rollback-20261003/focused.log'
}
$LogPath = [IO.Path]::GetFullPath($LogPath)
$outputRoot = Split-Path -Parent $LogPath
New-Item -ItemType Directory -Force -Path $outputRoot | Out-Null
$lines = [Collections.Generic.List[string]]::new()
$main = Get-Content -Raw -LiteralPath (Join-Path $projectRoot 's3/target/main.c')
foreach ($name in @('cota_u5_source_health_fresh', 'cota_u5_candidate_health_fresh')) {
    $match = [regex]::Match($main, '(?ms)^static bool\s+' + $name + '\s*\([^;{]*\)\s*\{.*?^\}')
    if (-not $match.Success) { throw "Missing actual target function $name" }
    [IO.File]::WriteAllText((Join-Path $outputRoot ($name + '.inc')), $match.Value + "`n", [Text.UTF8Encoding]::new($false))
}
foreach ($required in @('companion_s3_cota_u5_rollback_owner_init',
    'companion_s3_cota_u5_rollback_owner_poll', 'companion_s3_cota_u5_rollback_owner_start',
    'companion_s3_cota_u5_rollback_owner_source_allowed', 'cota_rollback_peer_phase_poll')) {
    if ($main -notmatch ($required + '\(')) { throw "Missing target rollback wiring: $required" }
}
$compiler = (Get-Command clang -ErrorAction Stop).Source
$exe = Join-Path $outputRoot 'test_s3_cota_u5_rollback_owner.exe'
$arguments = @('-std=c11', '-Wall', '-Wextra', '-Wpedantic', '-Werror',
    '-I', (Join-Path $projectRoot 's3/app'), '-I', $outputRoot,
    (Join-Path $projectRoot 's3/tests/host/test_s3_cota_u5_rollback_owner.c'),
    (Join-Path $projectRoot 's3/app/s3_cota_u5_rollback_owner.c'),
    (Join-Path $projectRoot 's3/app/s3_cota_session_owner.c'),
    (Join-Path $projectRoot 's3/app/s3_cota_snapshot.c'),
    (Join-Path $projectRoot 's3/app/s3_cota_u5_snapshot_owner.c'),
    (Join-Path $projectRoot 's3/app/s3_cota_u5_health_owner.c'),
    (Join-Path $projectRoot 's3/app/s3_cota_link.c'), '-o', $exe)
$lines.Add('RUN: actual rollback and transport owners, strict C11')
$arguments += '-DCOMPANION_COTA_USB_BOARD_ONLY=' + $(if ($UsbBoardOnly) { '1' } else { '0' })
foreach ($line in @(& $compiler @arguments @cotaHostCryptoArguments 2>&1)) { $lines.Add([string]$line) }
$code = $LASTEXITCODE
if ($code -eq 0) {
    foreach ($line in @(& $exe 2>&1)) { $lines.Add([string]$line) }
    $code = $LASTEXITCODE
}
$lines.Add('SCOPE: desktop wire/reconnect/replay/identity/ordering tests; no hardware acceptance')
$lines.Add("EXIT: $code")
$lines | Set-Content -LiteralPath $LogPath -Encoding utf8
$lines | Write-Output
exit $code
