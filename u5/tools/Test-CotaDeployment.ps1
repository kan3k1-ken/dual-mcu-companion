[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$u5Root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$projectRoot = Split-Path -Parent $u5Root
$output = Join-Path $u5Root 'target/artifacts/host-tools/cota-deployment'
$tinycrypt = Join-Path $u5Root 'third_party/mcuboot-2.4.0/ext/tinycrypt/lib'
$compiler = (Get-Command clang -ErrorAction Stop).Source
New-Item -ItemType Directory -Force -Path $output | Out-Null
$includes = @('-I', (Join-Path $u5Root 'app'), '-I', (Join-Path $tinycrypt 'include'))
$warnings = @('-std=c11', '-Wall', '-Wextra', '-Wpedantic', '-Werror')
$crypto = Join-Path $u5Root 'app/u5_cota_crypto.c'
$cryptoObject = Join-Path $output 'crypto-counted.obj'
& $compiler @warnings @includes '-Dcompanion_u5_cota_verify_es256=deployment_real_verify' `
    -c $crypto -o $cryptoObject
if ($LASTEXITCODE -ne 0) { throw 'Deployment real crypto object build failed.' }
$sources = @(
    (Join-Path $u5Root 'app/u5_cota_deployment.c'),
    (Join-Path $tinycrypt 'source/sha256.c'),
    (Join-Path $tinycrypt 'source/ecc.c'),
    (Join-Path $tinycrypt 'source/ecc_dsa.c'),
    (Join-Path $tinycrypt 'source/utils.c')
)
$hostExecutable = Join-Path $output 'test_deployment.exe'
& $compiler @warnings @includes (Join-Path $u5Root 'tests/host/test_u5_cota_deployment.c') `
    $cryptoObject @sources -o $hostExecutable
if ($LASTEXITCODE -ne 0) { throw 'Deployment real TinyCrypt host build failed.' }
& $hostExecutable
if ($LASTEXITCODE -ne 0) { throw 'Deployment real TinyCrypt host test failed.' }

# Native register values/masks come verbatim from the pinned CMSIS/HAL.
# Only memory-mapped endpoints are replaced by desktop fixtures.
$cmsis = Get-Content -LiteralPath (Join-Path $u5Root 'target/Drivers/CMSIS/Device/ST/STM32U5xx/Include/stm32u575xx.h')
$hal = Get-Content -LiteralPath (Join-Path $u5Root 'target/Drivers/STM32U5xx_HAL_Driver/Inc/stm32u5xx_hal_flash.h')
$definitions = @($cmsis | Where-Object { $_ -match '^#define (FLASH_(OPTR_|WRP1[AB]R_|NSBOOTADD[01]R_|SECBOOTADD0R_|NSCR_)|UID_BASE|FLASHSIZE_BASE)' })
$definitions += @($hal | Where-Object { $_ -match '^#define OB_RDP_LEVEL_' })
$stub = @(
    '#ifndef DEPLOYMENT_DESKTOP_HAL_H', '#define DEPLOYMENT_DESKTOP_HAL_H',
    '#include <stdint.h>',
    'typedef struct { volatile uint32_t OPTR, WRP1AR, WRP1BR, NSBOOTADD0R, NSBOOTADD1R, SECBOOTADD0R, NSCR; } deployment_flash_fixture_t;',
    'typedef struct { volatile uint32_t VTOR; } deployment_scb_fixture_t;',
    'extern deployment_flash_fixture_t native_flash;',
    'extern deployment_scb_fixture_t native_scb;',
    '#define FLASH (&native_flash)', '#define SCB (&native_scb)'
) + $definitions + '#endif'
$stubPath = Join-Path $output 'stm32u5xx_hal.h'
$stub | Set-Content -Encoding ascii -LiteralPath $stubPath
$native = Join-Path $output 'test_deployment_native.exe'
& $compiler @warnings @includes -I $output -I (Join-Path $u5Root 'target') `
    (Join-Path $u5Root 'tests/host/test_u5_cota_deployment_native.c') $crypto @sources -o $native
if ($LASTEXITCODE -ne 0) { throw 'Deployment current-source native read test build failed.' }
$releaseBoot = Join-Path $projectRoot 'artifacts/u5/u5-cota-recovery-mcuboot-build-20261115/u5-92f6e3f-release-mcuboot.bin'
& $native $releaseBoot
if ($LASTEXITCODE -ne 0) { throw 'Deployment current-source native read test failed.' }
& $native $releaseBoot production-bound
if ($LASTEXITCODE -ne 0) { throw 'Deployment issued production witness/native target test failed.' }
Write-Output ('Native register fixture SHA256=' + (Get-FileHash -LiteralPath $stubPath -Algorithm SHA256).Hash.ToLowerInvariant())
