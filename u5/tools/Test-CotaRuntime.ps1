[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$u5Root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$integrationRoot = [IO.Path]::GetFullPath((Join-Path $u5Root '..'))
$taskSegment = if ([string]::IsNullOrWhiteSpace($env:EMBEDDED_TASK_ID)) { 'direct-run' } else { $env:EMBEDDED_TASK_ID }
if ($taskSegment -notmatch '^[A-Za-z0-9][A-Za-z0-9._-]{0,63}$') {
    throw 'Invalid task ID for isolated COTA runtime test output.'
}
# A crashed Windows test can retain its executable; keep retries isolated.
$outputRoot = Join-Path $integrationRoot "artifacts\u5\host-tests\$taskSegment\cota-runtime"
$output = Join-Path $outputRoot "test_u5_cota_runtime-$PID.exe"
$tinycrypt = Join-Path $u5Root 'third_party\mcuboot-2.4.0\ext\tinycrypt\lib'
$compiler = (Get-Command clang -ErrorAction Stop).Source

New-Item -ItemType Directory -Force -Path $outputRoot | Out-Null
& $compiler -std=c11 -Wall -Wextra -Wpedantic -Werror -Wno-default-const-init-var-unsafe `
    -I (Join-Path $u5Root 'target') `
    (Join-Path $u5Root 'target/companion_cota_runtime.c') `
    -I (Join-Path $u5Root 'app') `
    -I (Join-Path $u5Root 'bsp') `
    -I (Join-Path $u5Root 'bootloader\include') `
    -I (Join-Path $u5Root '../contracts') `
    -I (Join-Path $tinycrypt 'include') `
    (Join-Path $u5Root 'tests\host\test_u5_cota_runtime.c') `
    (Join-Path $u5Root 'app\u5_cota_package.c') `
    (Join-Path $u5Root 'app\u5_cota_trust_policy.c') `
    (Join-Path $u5Root 'app\u5_cota_crypto.c') `
    (Join-Path $u5Root 'app\u5_cota_reader.c') `
    (Join-Path $u5Root 'app\u5_cota_session_owner.c') `
    (Join-Path $u5Root 'app\u5_cota_snapshot.c') `
    (Join-Path $u5Root 'app\u5_cota_health.c') `
    (Join-Path $u5Root 'app\u5_cota_peer_facts.c') `
    (Join-Path $u5Root 'app\u5_cota_hello.c') `
    (Join-Path $u5Root 'app\u5_cota_admit.c') `
    (Join-Path $u5Root 'app\u5_cota_image_transfer.c') `
    (Join-Path $u5Root 'app\u5_cota_install_journal.c') `
    (Join-Path $u5Root 'app\u5_cota_install_owner.c') `
    (Join-Path $u5Root 'app\u5_ota_staging.c') `
    (Join-Path $u5Root 'bsp\u5_s3_uart_adapter.c') `
    (Join-Path $u5Root '../contracts/observation_protocol.c') `
    (Join-Path $u5Root '../contracts/uart_protocol.c') `
    (Join-Path $u5Root 'app\u5_cota_link.c') `
    (Join-Path $u5Root 'app\u5_cota_pair_auth.c') `
    (Join-Path $tinycrypt 'source\sha256.c') `
    (Join-Path $tinycrypt 'source\hmac.c') `
    (Join-Path $tinycrypt 'source\ecc.c') `
    (Join-Path $tinycrypt 'source\ecc_dsa.c') `
    (Join-Path $tinycrypt 'source\utils.c') -o $output
if ($LASTEXITCODE -ne 0) { throw 'U5 COTA owner host build failed.' }

& $output
if ($LASTEXITCODE -ne 0) { throw 'U5 COTA owner host test failed.' }
