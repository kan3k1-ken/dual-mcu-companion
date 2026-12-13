[CmdletBinding()]
param([string]$OutputRoot)

$ErrorActionPreference = 'Stop'
$s3Root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$integrationRoot = [IO.Path]::GetFullPath((Join-Path $s3Root '..'))
if ([string]::IsNullOrWhiteSpace($OutputRoot)) {
    $OutputRoot = Join-Path $integrationRoot 'artifacts\s3\network-ready-gate-20260927'
}
$outputRoot = [IO.Path]::GetFullPath($OutputRoot)
$testBinary = Join-Path $outputRoot 'network-gate-test.exe'
$clang = (Get-Command clang -ErrorAction Stop).Source

New-Item -ItemType Directory -Force -Path $outputRoot | Out-Null
& $clang -std=c11 -Wall -Wextra -Wpedantic -Werror `
    -I (Join-Path $s3Root 'components\cap_system\include') `
    -I (Join-Path $s3Root 'app') `
    (Join-Path $s3Root 'tests\host\test_s3_network_gate.c') `
    (Join-Path $s3Root 'app\wifi_credentials.c') -o $testBinary
if ($LASTEXITCODE -ne 0) { throw 'S3 network readiness test compile failed.' }

& $testBinary
if ($LASTEXITCODE -ne 0) { throw 'S3 network readiness test failed.' }

Write-Output 'PASS: S3 network readiness offline and recovery facts'
