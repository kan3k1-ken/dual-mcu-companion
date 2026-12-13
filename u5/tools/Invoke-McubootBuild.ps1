[CmdletBinding(DefaultParameterSetName = 'ExternalKey')]
param(
    [string]$LogPath,
    [Parameter(Mandatory = $true, ParameterSetName = 'ExternalKey')][string]$SigningKeyPath,
    [Parameter(Mandatory = $true, ParameterSetName = 'TestKey')][switch]$TestEphemeralKey
)

$ErrorActionPreference = 'Stop'
$integrationRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$bootRoot = Join-Path $integrationRoot 'u5\bootloader'
$buildRoot = Join-Path $integrationRoot 'u5\target\artifacts\mcuboot-build'
$toolchain = Join-Path $integrationRoot 'u5\target\cmake\gcc-arm-none-eabi.cmake'
$linker = Join-Path $bootRoot 'STM32U575xx_BOOTLOADER.ld'
$cubeCltRoot = if ($env:STM32_CUBE_CLT_ROOT) { $env:STM32_CUBE_CLT_ROOT } elseif (Get-Command arm-none-eabi-gcc -ErrorAction SilentlyContinue) { Split-Path -Parent (Split-Path -Parent (Split-Path -Parent (Get-Command arm-none-eabi-gcc).Source)) } else { throw "Set STM32_CUBE_CLT_ROOT or add STM32CubeCLT GNU tools to PATH." }
$cmake = Join-Path $cubeCltRoot 'CMake\bin\cmake.exe'
$ninja = Join-Path $cubeCltRoot 'Ninja\bin\ninja.exe'
$armBin = Join-Path $cubeCltRoot 'GNU-tools-for-STM32\bin'
$generatedRoot = Join-Path $buildRoot 'generated'
if ([string]::IsNullOrWhiteSpace($LogPath)) {
    $LogPath = Join-Path $integrationRoot 'artifacts\u5\mcuboot-build\latest.log'
}
New-Item -ItemType Directory -Force -Path (Split-Path -Parent $LogPath) | Out-Null
New-Item -ItemType Directory -Force -Path $buildRoot | Out-Null
New-Item -ItemType Directory -Force -Path $generatedRoot | Out-Null
$env:PATH = "$armBin;" + $env:PATH

$mcubootTools = & (Join-Path $PSScriptRoot 'Initialize-McubootTools.ps1')
$python = $mcubootTools.Python
$env:PYTHONPATH = $mcubootTools.PythonPath
$imgtool = Join-Path $integrationRoot 'u5\third_party\mcuboot-2.4.0\scripts\imgtool.py'
$temporaryKey = $null
if ($TestEphemeralKey) {
    $temporaryKey = Join-Path ([IO.Path]::GetTempPath()) ('companion-u5-mcuboot-' + [guid]::NewGuid().ToString('N') + '.pem')
    & $python -3 $imgtool keygen --key $temporaryKey --type ecdsa-p256
    if ($LASTEXITCODE -ne 0) { throw 'Unable to generate ephemeral MCUboot build key.' }
    $resolvedKey = $temporaryKey
} else {
    $resolvedKey = [IO.Path]::GetFullPath($SigningKeyPath)
    if ($resolvedKey.StartsWith($integrationRoot + [IO.Path]::DirectorySeparatorChar,
            [StringComparison]::OrdinalIgnoreCase)) {
        throw 'Signing private keys must remain outside the companion-core repository.'
    }
    if (-not (Test-Path -LiteralPath $resolvedKey -PathType Leaf)) {
        throw "Signing key does not exist: $resolvedKey"
    }
}
$publicKeyC = Join-Path $generatedRoot 'mcuboot_public_key.c'
$keyTableC = Join-Path $generatedRoot 'mcuboot_key_table.c'
try {
    & $python -3 $imgtool getpub --key $resolvedKey --encoding lang-c --output $publicKeyC
    if ($LASTEXITCODE -ne 0) { throw 'Unable to generate MCUboot public-key source.' }
    @'
#include <bootutil/sign_key.h>
#include "mcuboot_public_key.c"

const struct bootutil_key bootutil_keys[] = {
    { .key = ecdsa_pub_key, .len = &ecdsa_pub_key_len },
};
const int bootutil_key_cnt = 1;
'@ | Set-Content -LiteralPath $keyTableC -Encoding ascii
} finally {
    if ($temporaryKey -and (Test-Path -LiteralPath $temporaryKey)) {
        Remove-Item -LiteralPath $temporaryKey -Force
    }
}

& $cmake -S $bootRoot -B $buildRoot -G Ninja "-DCMAKE_MAKE_PROGRAM=$ninja" `
    "-DCMAKE_TOOLCHAIN_FILE=$toolchain" "-DCOMPANION_LINKER_SCRIPT=$linker" `
    "-DCOMPANION_MCUBOOT_PUBLIC_KEY_C=$keyTableC" `
    '-DCMAKE_BUILD_TYPE=Release' '-Wno-dev' 2>&1 | Tee-Object -FilePath $LogPath
if ($LASTEXITCODE -ne 0) {
    throw "U5 MCUboot configure failed with exit code $LASTEXITCODE."
}
& $cmake --build $buildRoot 2>&1 | Tee-Object -FilePath $LogPath -Append
if ($LASTEXITCODE -ne 0) {
    throw "U5 MCUboot build failed with exit code $LASTEXITCODE."
}
