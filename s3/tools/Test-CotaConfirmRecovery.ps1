[CmdletBinding()]
param([string]$LogPath)

$ErrorActionPreference = 'Stop'
$projectRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
if ([string]::IsNullOrWhiteSpace($LogPath)) {
    $LogPath = Join-Path $projectRoot 'artifacts\s3\cota-confirm-recovery-20260929\focused.log'
}
$LogPath = [IO.Path]::GetFullPath($LogPath)
$outputRoot = Split-Path -Parent $LogPath
New-Item -ItemType Directory -Force -Path $outputRoot | Out-Null
$executable = Join-Path $outputRoot 'test_s3_cota_confirm_recovery.exe'
$compiler = (Get-Command clang -ErrorAction Stop).Source
$arguments = @(
    '-std=c11', '-Wall', '-Wextra', '-Wpedantic', '-Werror',
    '-I', (Join-Path $projectRoot 's3\app'),
    (Join-Path $projectRoot 's3\tests\host\test_s3_cota_confirm_recovery.c'),
    (Join-Path $projectRoot 's3\app\joint_ota_coordinator.c'),
    (Join-Path $projectRoot 's3\app\joint_ota_journal.c'),
    (Join-Path $projectRoot 's3\app\s3_cota_decision_journal.c'),
    (Join-Path $projectRoot 's3\app\s3_cota_decision_binding.c'),
    '-o', $executable
)
$compileOutput = @(& $compiler @arguments 2>&1)
$code = $LASTEXITCODE
$lines = @('RUN: clang C11 S3 COTA confirmation/recovery') + $compileOutput
if ($code -eq 0) {
    $lines += @(& $executable 2>&1)
    $code = $LASTEXITCODE
}
$lines += "EXIT: $code"
$lines | Set-Content -Encoding utf8 -LiteralPath $LogPath
$lines | Write-Output
exit $code
