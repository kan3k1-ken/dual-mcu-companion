[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$u5Root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$output = Join-Path $u5Root 'target\artifacts\host-tools\test_u5_ota_rollback_counter.exe'
New-Item -ItemType Directory -Force -Path (Split-Path -Parent $output) | Out-Null
$compiler = (Get-Command clang -ErrorAction Stop).Source
& $compiler -std=c11 -Wall -Wextra -Werror -I (Join-Path $u5Root 'bootloader\include') `
    (Join-Path $u5Root 'tests\host\test_u5_ota_rollback_counter.c') `
    (Join-Path $u5Root 'bootloader\src\u5_ota_rollback_counter.c') -o $output
if ($LASTEXITCODE -ne 0) { throw 'U5 OTA rollback-counter host build failed.' }
& $output
if ($LASTEXITCODE -ne 0) { throw 'U5 OTA rollback-counter host test failed.' }
