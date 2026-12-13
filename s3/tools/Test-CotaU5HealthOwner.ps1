[CmdletBinding()]
param([string]$LogPath, [switch]$UsbBoardOnly)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'Get-CotaHostCryptoArguments.ps1')
$cotaHostCryptoArguments = @(Get-CotaHostCryptoArguments)
$projectRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
if ([string]::IsNullOrWhiteSpace($LogPath)) {
    $LogPath = Join-Path $projectRoot 'artifacts\s3\cota-u5-health-consumer-20260927\focused.log'
}
$LogPath = [IO.Path]::GetFullPath($LogPath)
$outputRoot = Split-Path -Parent $LogPath
New-Item -ItemType Directory -Force -Path $outputRoot | Out-Null
$executable = Join-Path $outputRoot 'test_s3_cota_u5_health_owner.exe'
$compiler = (Get-Command clang -ErrorAction Stop).Source
$arguments = @(
    '-std=c11', '-Wall', '-Wextra', '-Wpedantic', '-Werror',
    '-I', (Join-Path $projectRoot 's3\app'),
    (Join-Path $projectRoot 's3\tests\host\test_s3_cota_u5_health_owner.c'),
    (Join-Path $projectRoot 's3\app\s3_cota_link.c'),
    (Join-Path $projectRoot 's3\app\s3_cota_session_owner.c'),
    (Join-Path $projectRoot 's3\app\s3_cota_snapshot.c'),
    (Join-Path $projectRoot 's3\app\s3_cota_u5_snapshot_owner.c'),
    (Join-Path $projectRoot 's3\app\s3_cota_u5_health_owner.c'),
    '-o', $executable
)
$arguments += '-DCOMPANION_COTA_USB_BOARD_ONLY=' + $(if ($UsbBoardOnly) { '1' } else { '0' })
$compileOutput = @(& $compiler @arguments @cotaHostCryptoArguments 2>&1)
$code = $LASTEXITCODE
$lines = @('RUN: clang C11 S3 U5 HEALTH owner') + $compileOutput
if ($code -eq 0) {
    $lines += @(& $executable 2>&1)
    $code = $LASTEXITCODE
}
$lines += "EXIT: $code"
$lines | Set-Content -Encoding utf8 -LiteralPath $LogPath
$lines | Write-Output
exit $code
