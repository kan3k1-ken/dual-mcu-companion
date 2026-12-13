[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$u5Root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$output = Join-Path $u5Root 'target\artifacts\host-tools\test_u5_power_adc_hal_gate.exe'
$compiler = (Get-Command clang -ErrorAction Stop).Source

New-Item -ItemType Directory -Force -Path (Split-Path -Parent $output) | Out-Null
& $compiler -std=c11 -Wall -Wextra -Wpedantic -Werror `
    -I (Join-Path $u5Root 'bsp') `
    -I (Join-Path $u5Root 'app') `
    (Join-Path $u5Root 'tests\host\test_u5_power_adc_hal_gate.c') `
    (Join-Path $u5Root 'bsp\u5_power_adc_hal_reader.c') `
    (Join-Path $u5Root 'bsp\u5_power_adc_target_backend.c') `
    (Join-Path $u5Root 'app\power_policy.c') `
    -o $output
if ($LASTEXITCODE -ne 0) { throw 'U5 uncalibrated power ADC gate host build failed.' }

& $output
if ($LASTEXITCODE -ne 0) { throw 'U5 uncalibrated power ADC gate host test failed.' }
Write-Output 'PASS: uncalibrated ADC read, converted sample and power decision remain unavailable'
