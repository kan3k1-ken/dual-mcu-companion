[CmdletBinding()]
param([string]$LogPath, [switch]$UsbBoardOnly)

$ErrorActionPreference = 'Stop'
$projectRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
if ([string]::IsNullOrWhiteSpace($LogPath)) {
    $LogPath = Join-Path $projectRoot 'artifacts\s3\cota-paired-finalization-20260930\focused.log'
}
$LogPath = [IO.Path]::GetFullPath($LogPath)
$outputRoot = Split-Path -Parent $LogPath
New-Item -ItemType Directory -Force -Path $outputRoot | Out-Null
$executable = Join-Path $outputRoot 'test_s3_cota_pair_finalization.exe'
$compiler = (Get-Command clang -ErrorAction Stop).Source
$arguments = @(
    '-std=c11', '-Wall', '-Wextra', '-Wpedantic', '-Werror',
    '-I', (Join-Path $projectRoot 's3\app'),
    '-I', (Join-Path $projectRoot 'third_party\unity\src'),
    (Join-Path $projectRoot 'tests\host\test_s3_cota_pair_finalization.c'),
    (Join-Path $projectRoot 'third_party\unity\src\unity.c'),
    (Join-Path $projectRoot 's3\app\s3_cota_pair_finalization.c'),
    (Join-Path $projectRoot 's3\app\joint_ota_coordinator.c'),
    (Join-Path $projectRoot 's3\app\s3_cota_decision_journal.c'),
    (Join-Path $projectRoot 's3\app\s3_cota_snapshot.c'),
    '-o', $executable
)
$arguments += '-DCOMPANION_COTA_USB_BOARD_ONLY=' + $(if ($UsbBoardOnly) { '1' } else { '0' })
$compileOutput = @(& $compiler @arguments 2>&1)
$code = $LASTEXITCODE
$lines = @('RUN: clang C11 S3 COTA paired finalization proof') + $compileOutput
if ($code -eq 0) {
    $lines += @(& $executable 2>&1)
    $code = $LASTEXITCODE
}
$lines += "EXIT: $code"
$lines | Set-Content -Encoding utf8 -LiteralPath $LogPath
$lines | Write-Output
exit $code
