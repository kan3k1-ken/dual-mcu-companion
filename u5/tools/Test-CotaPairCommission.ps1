[CmdletBinding()]
param([string]$LogPath)
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$tiny = Join-Path $root 'u5/third_party/mcuboot-2.4.0/ext/tinycrypt/lib'
$out = Join-Path $root 'artifacts/u5/cota-trust-reaffirm-runtime-20261020/pair-commission-20261024'
New-Item -ItemType Directory -Force -Path $out | Out-Null
if ([string]::IsNullOrWhiteSpace($LogPath)) { $LogPath = Join-Path $out 'focused.log' }
$sources = @('u5/app/u5_cota_pair_commission.c','u5/app/u5_cota_pair_auth.c','u5/tests/host/test_u5_cota_pair_commission.c') | ForEach-Object { Join-Path $root $_ }
$sources += @('ecc.c','ecc_dh.c','aes_encrypt.c','ccm_mode.c','ctr_mode.c','sha256.c','hmac.c','utils.c') | ForEach-Object { Join-Path $tiny "source/$_" }
$dll = Join-Path $out 'u5_pair_commission.dll'
& clang -shared -std=c11 -O2 -Wall -Wextra -Werror -Wno-default-const-init-var-unsafe -Wno-unused-variable -I "$root/u5/app" -I "$root/u5/bsp" -I "$root/contracts" -I "$tiny/include" @sources -o $dll 2>&1 | Tee-Object -FilePath $LogPath
if ($LASTEXITCODE) { throw 'U5 pair commissioning focused build failed' }
$usbBody = [IO.File]::ReadAllText((Join-Path $root 'u5/target/u5_cota_pair_uart.c')) -replace '(?m)^#include [^\n]*\n', ''
[IO.File]::WriteAllText((Join-Path $out 'pair_uart_production.inc'), $usbBody)
$mainSource = [IO.File]::ReadAllText((Join-Path $root 'u5/target/Core/Src/main.c'))
$gateStart = $mainSource.IndexOf('static bool cota_pair_local_ready(')
$gateEnd = $mainSource.IndexOf('static int cota_pair_random(', $gateStart)
if ($gateStart -lt 0 -or $gateEnd -le $gateStart) { throw 'Production U5 main commissioning gate not found' }
[IO.File]::WriteAllText((Join-Path $out 'pair_uart_main_gate.inc'), $mainSource.Substring($gateStart, $gateEnd - $gateStart))
$vector = Get-Content (Join-Path $root 'artifacts/integration/cota-pair-commission-host-20261024/public-test-vectors.json') -Raw | ConvertFrom-Json
$pins = @('#ifndef U5_PAIR_UART_OFF', '#define COMPANION_U5_COTA_PAIR_PROVISION 1', '#endif', "#define COMPANION_U5_COTA_PAIR_GENERATION $($vector.public.generation)U")
foreach ($pin in @('HOST_PUBLIC:hostRecipientPoint','BINDING:bindingSha256','KEY_ID:keyId','S3_MAC:s3Mac','U5_UID:u5Uid')) {
    $fields = $pin.Split(':')
    $pins += '#define COMPANION_U5_COTA_PAIR_' + $fields[0] + ' "' + $vector.public.($fields[1]) + '"'
}
[IO.File]::WriteAllText((Join-Path $out 'pair_uart_test_pins.h'), ($pins -join "`n"))
foreach ($mode in @('ON', 'OFF')) {
    $uartDll = Join-Path $out "u5_pair_uart_$($mode.ToLower()).dll"
    $modeFlags = @(if ($mode -eq 'OFF') { '-DU5_PAIR_UART_OFF=1' })
    # Unused functions are SDK stubs deliberately compiled out in OFF variant;
    # the vendor ECDH translation unit also has an unused file-local RNG.
    & clang -shared -std=c11 -O2 -Wall -Wextra -Werror -Wno-default-const-init-var-unsafe -Wno-unused-variable -Wno-unused-function @modeFlags -I "$root/u5/app" -I "$root/u5/bsp" -I "$root/u5/target" -I "$root/u5/bootloader/include" -I "$root/contracts" -I "$tiny/include" -I $out @sources "$root/u5/app/u5_cota_pair_record.c" "$root/u5/tests/host/test_u5_cota_pair_uart.c" -o $uartDll 2>&1 | Tee-Object -FilePath $LogPath -Append
    if ($LASTEXITCODE) { throw "U5 pair UART $mode focused build failed" }
    [Environment]::SetEnvironmentVariable("U5_PAIR_UART_$($mode)_DLL", $uartDll, 'Process')
}
$env:U5_PAIR_COMMISSION_DLL = $dll
& python -B "$root/u5/tests/host/test_u5_cota_pair_commission.py" 2>&1 | Tee-Object -FilePath $LogPath -Append
if ($LASTEXITCODE) { throw 'U5 production pair commissioning focused tests failed' }
