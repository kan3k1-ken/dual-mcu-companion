[CmdletBinding()]
param()
$ErrorActionPreference = 'Stop'
$u5Root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$output = Join-Path $u5Root 'target\artifacts\host-tools\test_u5_cota_trial_ready_binding.exe'
$tinycrypt = Join-Path $u5Root 'third_party\mcuboot-2.4.0\ext\tinycrypt\lib'
New-Item -ItemType Directory -Force -Path (Split-Path -Parent $output) | Out-Null
$gcc = (Get-Command gcc -ErrorAction Stop).Source
& $gcc -std=c11 -Wall -Wextra -Wpedantic `
    -I (Join-Path $u5Root 'app') `
    -I (Join-Path $u5Root 'bsp') `
    -I (Join-Path $u5Root '..\contracts') `
    -I (Join-Path $tinycrypt 'include') `
    (Join-Path $u5Root 'tests\host\test_u5_cota_trial_ready_binding.c') `
    (Join-Path $u5Root 'app\u5_cota_trial_ready_binding.c') `
    (Join-Path $tinycrypt 'source\sha256.c') `
    (Join-Path $tinycrypt 'source\utils.c') `
    -o $output
if ($LASTEXITCODE -ne 0) { throw 'U5 COTA trial/ready binding host build failed.' }
& $output
if ($LASTEXITCODE -ne 0) { throw 'U5 COTA trial/ready binding host test failed.' }
