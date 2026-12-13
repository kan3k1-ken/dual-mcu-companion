[CmdletBinding()]
param([string]$LogPath)
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$suite = Join-Path $root 'artifacts/s3/joint-ota-coordinator-20260906'
$build = Join-Path $suite 'pair-commission-build'
if ([string]::IsNullOrWhiteSpace($LogPath)) {
    $LogPath = Join-Path $root 'artifacts/s3/cota-trust-reaffirm-runtime-20261020/pair-commission-focused-20261024.log'
}
New-Item -ItemType Directory -Force -Path (Split-Path -Parent $LogPath) | Out-Null
$mbedtls = Join-Path $env:USERPROFILE '.platformio/packages/framework-espidf/components/mbedtls/mbedtls'
$compiler = (Get-Command clang -ErrorAction Stop).Source
& cmake -S (Join-Path $suite 'pair-commission-host') -B $build -G Ninja "-DCMAKE_C_COMPILER=$compiler" -DCMAKE_BUILD_TYPE=Release "-DMBEDTLS_SOURCE=$mbedtls" 2>&1 | Tee-Object -FilePath $LogPath
if ($LASTEXITCODE) { throw 'S3 pair commissioning host configure failed' }
& cmake --build $build --target s3_pair_commission_host s3_pair_usb_on s3_pair_usb_off s3_pair_usb_console --parallel 4 2>&1 | Tee-Object -FilePath $LogPath -Append
if ($LASTEXITCODE) { throw 'S3 pair commissioning host build failed' }
$env:S3_PAIR_COMMISSION_DLL = Join-Path $build 'libs3_pair_commission_host.dll'
$env:S3_PAIR_USB_ON_DLL = Join-Path $build 'libs3_pair_usb_on.dll'
$env:S3_PAIR_USB_CONSOLE_DLL = Join-Path $build 'libs3_pair_usb_console.dll'
$env:S3_PAIR_USB_OFF_DLL = Join-Path $build 'libs3_pair_usb_off.dll'
& python -B (Join-Path $suite 'test_pair_commission.py') 2>&1 | Tee-Object -FilePath $LogPath -Append
if ($LASTEXITCODE) { throw 'S3 production pair commissioning tests failed' }

& python -B (Join-Path $root 's3/tests/host/test_cota_pair_usb_observation.py') 2>&1 | Tee-Object -FilePath $LogPath -Append
if ($LASTEXITCODE) { throw 'S3 production pair USB observation regressions failed' }
