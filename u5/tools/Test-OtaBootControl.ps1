[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$u5Root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$output = Join-Path $u5Root 'target\artifacts\host-tools\test_u5_ota_boot_control.exe'
New-Item -ItemType Directory -Force -Path (Split-Path -Parent $output) | Out-Null
$compiler = (Get-Command clang -ErrorAction Stop).Source
& $compiler -std=c11 -Wall -Wextra -Werror -I (Join-Path $u5Root 'app') `
    (Join-Path $u5Root 'tests\host\test_u5_ota_boot_control.c') `
    (Join-Path $u5Root 'app\u5_ota_boot_control.c') -o $output
if ($LASTEXITCODE -ne 0) { throw 'U5 OTA boot-control host build failed.' }
& $output
if ($LASTEXITCODE -ne 0) { throw 'U5 OTA boot-control host test failed.' }
