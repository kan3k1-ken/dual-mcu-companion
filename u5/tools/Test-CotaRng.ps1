[CmdletBinding()]
param()
$ErrorActionPreference = 'Stop'
$u5Root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$output = Join-Path $u5Root 'target/artifacts/host-tools/test_u5_cota_rng.exe'
New-Item -ItemType Directory -Force (Split-Path -Parent $output) | Out-Null
& clang -std=c11 -Wall -Wextra -Wpedantic -Werror -include (Join-Path $u5Root 'tests/host/cota_rng_hal_stub.h') -I (Join-Path $u5Root 'target/Core/Inc') (Join-Path $u5Root 'target/Core/Src/rng.c') (Join-Path $u5Root 'tests/host/test_u5_cota_rng.c') -o $output
if ($LASTEXITCODE -ne 0) { throw 'U5 RNG host build failed' }
& $output
if ($LASTEXITCODE -ne 0) { throw 'U5 RNG host test failed' }
