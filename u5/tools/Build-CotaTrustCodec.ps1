[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$boardRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$output = Join-Path $boardRoot 'target\artifacts\host-tools\cota_trust_codec.exe'
$tinycrypt = Join-Path $boardRoot 'third_party\mcuboot-2.4.0\ext\tinycrypt\lib'
$compiler = (Get-Command clang -ErrorAction Stop).Source
New-Item -ItemType Directory -Force -Path (Split-Path -Parent $output) | Out-Null
& $compiler -std=c11 -Wall -Wextra -Wpedantic -Werror '-Wl,--no-insert-timestamp' `
    -I (Join-Path $boardRoot 'app') -I (Join-Path $tinycrypt 'include') `
    (Join-Path $PSScriptRoot 'cota_trust_codec.c') `
    (Join-Path $boardRoot 'app\u5_cota_trust_policy.c') `
    (Join-Path $boardRoot 'app\u5_cota_crypto.c') `
    (Join-Path $tinycrypt 'source\sha256.c') (Join-Path $tinycrypt 'source\ecc.c') `
    (Join-Path $tinycrypt 'source\ecc_dsa.c') (Join-Path $tinycrypt 'source\utils.c') -o $output
if ($LASTEXITCODE -ne 0) { throw 'Production COTA Trust codec host build failed.' }
[pscustomobject]@{ Path = $output; Sha256 = (Get-FileHash -LiteralPath $output -Algorithm SHA256).Hash.ToLowerInvariant() }
