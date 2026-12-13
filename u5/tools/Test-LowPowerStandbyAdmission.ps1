[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$projectRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$sourceRoot = Join-Path $projectRoot 'u5'
$testRoot = Join-Path $sourceRoot 'tests\host'
$appRoot = Join-Path $sourceRoot 'app'
$outputRoot = Join-Path $projectRoot 'artifacts\u5\host-tests\low-power-standby-admission-20261001'
$output = Join-Path $outputRoot 'test_u5_low_power_standby_admission.exe'
$compiler = (Get-Command clang -ErrorAction Stop).Source

New-Item -ItemType Directory -Force -Path $outputRoot | Out-Null
& $compiler -std=c11 -Wall -Wextra -Wpedantic -Werror `
    -I $appRoot `
    (Join-Path $testRoot 'test_u5_low_power_standby_admission.c') `
    (Join-Path $appRoot 'u5_low_power_runtime.c') `
    -o $output
if ($LASTEXITCODE -ne 0) { throw 'U5 low-power standby admission host build failed.' }

& $output
if ($LASTEXITCODE -ne 0) { throw 'U5 low-power standby admission fault matrix failed.' }
Write-Output 'PASS: standby requires quiescent state, safe outputs, persistence readiness, and configured external wake sources'
