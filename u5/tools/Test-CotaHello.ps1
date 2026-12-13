[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$u5Root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$output = Join-Path $u5Root 'target\artifacts\host-tools\test_u5_cota_hello.exe'
$tinycrypt = Join-Path $u5Root 'third_party\mcuboot-2.4.0\ext\tinycrypt\lib'
New-Item -ItemType Directory -Force -Path (Split-Path -Parent $output) | Out-Null
$compiler = (Get-Command clang -ErrorAction Stop).Source
& $compiler -std=c11 -Wall -Wextra -Werror -Wno-default-const-init-var-unsafe `
    -I (Join-Path $u5Root 'app') `
    -I (Join-Path $tinycrypt 'include') `
    (Join-Path $u5Root 'tests\host\test_u5_cota_hello.c') `
    (Join-Path $u5Root 'app\u5_cota_hello.c') `
    (Join-Path $u5Root 'app\u5_cota_link.c') `
    (Join-Path $u5Root 'app\u5_cota_pair_auth.c') `
    (Join-Path $tinycrypt 'source\hmac.c') `
    (Join-Path $tinycrypt 'source\sha256.c') `
    (Join-Path $tinycrypt 'source\utils.c') -o $output
if ($LASTEXITCODE -ne 0) { throw 'U5 COTA HELLO host build failed.' }
& $output
if ($LASTEXITCODE -ne 0) { throw 'U5 COTA HELLO host test failed.' }
