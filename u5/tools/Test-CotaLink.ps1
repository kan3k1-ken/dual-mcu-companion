[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$u5Root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$tinycrypt = Join-Path $u5Root 'third_party\mcuboot-2.4.0\ext\tinycrypt\lib'
$output = Join-Path $u5Root 'target\artifacts\host-tools\test_u5_cota_link.exe'
New-Item -ItemType Directory -Force -Path (Split-Path -Parent $output) | Out-Null
$compiler = (Get-Command clang -ErrorAction Stop).Source
& $compiler -std=c11 -Wall -Wextra -Werror -Wno-default-const-init-var-unsafe `
    -I (Join-Path $u5Root 'app') `
    -I (Join-Path $tinycrypt 'include') `
    (Join-Path $u5Root 'tests\host\test_u5_cota_link.c') `
    (Join-Path $u5Root 'app\u5_cota_link.c') `
    (Join-Path $u5Root 'app\u5_cota_pair_auth.c') `
    (Join-Path $tinycrypt 'source\hmac.c') `
    (Join-Path $tinycrypt 'source\sha256.c') `
    (Join-Path $tinycrypt 'source\utils.c') -o $output
if ($LASTEXITCODE -ne 0) { throw 'U5 COTA link host build failed.' }
$vectorPath = Join-Path $u5Root '..\artifacts\integration\cota-link-v1-20260906\vectors.json'
$vectors = Get-Content -LiteralPath $vectorPath -Raw | ConvertFrom-Json
& $output $vectors.frames.hello_request $vectors.frames.hello_response `
    $vectors.frames.maximum_envelope $vectors.frames.decision_envelope
if ($LASTEXITCODE -ne 0) { throw 'U5 COTA link host test failed.' }
