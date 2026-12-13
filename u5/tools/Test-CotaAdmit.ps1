[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$u5Root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$output = Join-Path $u5Root 'target\artifacts\host-tools\test_u5_cota_admit.exe'
$tinycrypt = Join-Path $u5Root 'third_party\mcuboot-2.4.0\ext\tinycrypt\lib'
$compiler = (Get-Command clang -ErrorAction Stop).Source

New-Item -ItemType Directory -Force -Path (Split-Path -Parent $output) | Out-Null
& $compiler -std=c11 -Wall -Wextra -Wpedantic -Werror -Wno-default-const-init-var-unsafe `
    -I (Join-Path $u5Root 'app') `
    -I (Join-Path $u5Root 'bsp') `
    -I (Join-Path $u5Root '../contracts') `
    -I (Join-Path $tinycrypt 'include') `
    (Join-Path $u5Root 'tests\host\test_u5_cota_admit.c') `
    (Join-Path $u5Root 'app\u5_cota_package.c') `
    (Join-Path $u5Root 'app\u5_cota_reader.c') `
    (Join-Path $u5Root 'app\u5_cota_session_owner.c') `
    (Join-Path $u5Root 'app\u5_cota_admit.c') `
    (Join-Path $u5Root 'app\u5_cota_hello.c') `
    (Join-Path $u5Root 'bsp\u5_s3_uart_adapter.c') `
    (Join-Path $u5Root '../contracts/observation_protocol.c') `
    (Join-Path $u5Root '../contracts/uart_protocol.c') `
    (Join-Path $u5Root 'app\u5_cota_link.c') `
    (Join-Path $u5Root 'app\u5_cota_pair_auth.c') `
    (Join-Path $u5Root 'app\u5_cota_crypto.c') `
    (Join-Path $tinycrypt 'source\sha256.c') `
    (Join-Path $tinycrypt 'source\hmac.c') `
    (Join-Path $tinycrypt 'source\ecc.c') `
    (Join-Path $tinycrypt 'source\ecc_dsa.c') `
    (Join-Path $tinycrypt 'source\utils.c') -o $output
if ($LASTEXITCODE -ne 0) { throw 'U5 COTA ADMIT host build failed.' }

& $output
if ($LASTEXITCODE -ne 0) { throw 'U5 COTA ADMIT host test failed.' }
