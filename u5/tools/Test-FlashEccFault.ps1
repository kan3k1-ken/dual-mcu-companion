[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$u5Root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$output = Join-Path $u5Root 'target\artifacts\host-tools\test_u5_flash_ecc_fault.exe'
$compiler = (Get-Command clang -ErrorAction Stop).Source

New-Item -ItemType Directory -Force -Path (Split-Path -Parent $output) | Out-Null
& $compiler -std=c11 -Wall -Wextra -Wpedantic -Werror `
    -I (Join-Path $u5Root 'target') `
    (Join-Path $u5Root 'tests\host\test_u5_flash_ecc_fault.c') `
    (Join-Path $u5Root 'target\u5_flash_ecc_fault.c') -o $output
if ($LASTEXITCODE -ne 0) { throw 'U5 Flash ECCD snapshot host build failed.' }

& $output
if ($LASTEXITCODE -ne 0) { throw 'U5 Flash ECCD snapshot host test failed.' }
