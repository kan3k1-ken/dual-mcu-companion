[CmdletBinding()]
param([string]$LogPath)

$ErrorActionPreference = 'Stop'
$projectRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
if ([string]::IsNullOrWhiteSpace($LogPath)) {
    $LogPath = Join-Path $projectRoot 'artifacts\s3\cota-decision-runtime-binding-20260924\focused.log'
}
$LogPath = [IO.Path]::GetFullPath($LogPath)
$outputRoot = Split-Path -Parent $LogPath
New-Item -ItemType Directory -Force -Path $outputRoot | Out-Null
$executable = Join-Path $outputRoot 'test_s3_cota_decision_binding.exe'
$compiler = (Get-Command clang -ErrorAction Stop).Source
$arguments = @(
    '-std=c11', '-Wall', '-Wextra', '-Wpedantic', '-Werror',
    '-I', (Join-Path $projectRoot 's3\app'),
    (Join-Path $projectRoot 's3\tests\host\test_s3_cota_decision_binding.c'),
    (Join-Path $projectRoot 's3\app\s3_cota_decision_binding.c'),
    (Join-Path $projectRoot 's3\app\s3_cota_decision_journal.c'),
    (Join-Path $projectRoot 's3\app\joint_ota_coordinator.c'),
    '-o', $executable
)
$compileOutput = @(& $compiler @arguments 2>&1)
$compileCode = $LASTEXITCODE
$lines = @('RUN: clang C11 decision binding focused tests') + $compileOutput
if ($compileCode -eq 0) {
    $testOutput = @(& $executable 2>&1)
    $testCode = $LASTEXITCODE
    $lines += $testOutput
} else {
    $testCode = $compileCode
}
$lines += "EXIT: $testCode"
$lines | Set-Content -Encoding utf8 -LiteralPath $LogPath
$lines | Write-Output
exit $testCode
