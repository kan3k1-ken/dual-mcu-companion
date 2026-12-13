[CmdletBinding()]
param(
    [string]$LogPath,
    [string]$PublicKeyC,
    [ValidateSet('Debug', 'Release')][string]$Configuration = 'Debug',
    [ValidatePattern('^ota-app-[A-Za-z0-9][A-Za-z0-9_-]{0,48}$')]
    [string]$BuildName = 'ota-app-build',
    [switch]$Incremental,
    [switch]$UsbBoardOnly,
    [switch]$UsbDesktopTof,
    [switch]$FirstTrustCommissioning,
    [string]$PairCommissionPublicConfig
)

$ErrorActionPreference = 'Stop'
$integrationRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$leaseModule = Join-Path $integrationRoot 'tools\lib\workspace\WorkspaceLease.psm1'
Import-Module $leaseModule -Force
$leaseRunId = if ([string]::IsNullOrWhiteSpace($env:EMBEDDED_VERIFICATION_RUN_ID)) {
    'u5-ota-app-build-' + [DateTime]::UtcNow.ToString('yyyyMMddHHmmssfff')
} else {
    $env:EMBEDDED_VERIFICATION_RUN_ID
}
$leaseTaskId = if ([string]::IsNullOrWhiteSpace($env:EMBEDDED_TASK_ID)) {
    'u5-ota-primary-linker-v1-20260905'
} else {
    $env:EMBEDDED_TASK_ID
}
$lease = Enter-WorkspaceLease -Lane u5 -Resource build -TaskId $leaseTaskId -RunId $leaseRunId `
    -LockRoot (Join-Path $integrationRoot 'artifacts\u5\locks') -FailFast

try {
    if ([string]::IsNullOrWhiteSpace($LogPath)) {
        $LogPath = Join-Path $integrationRoot 'artifacts\u5\ota-app-build\latest.log'
    }
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $LogPath) | Out-Null

    $targetRoot = Join-Path $integrationRoot 'u5\target'
    $artifactRoot = [IO.Path]::GetFullPath((Join-Path $targetRoot 'artifacts'))
    $buildRoot = [IO.Path]::GetFullPath((Join-Path $artifactRoot $BuildName))
    if ((Split-Path -Parent $buildRoot) -cne $artifactRoot) {
        throw 'U5 Primary output must be one bounded ota-app-* directory under target artifacts.'
    }
    $toolchain = Join-Path $targetRoot 'cmake\gcc-arm-none-eabi.cmake'
    $linkerScript = Join-Path $targetRoot 'STM32U575xx_OTA_APP.ld'
    $cubeCltRoot = if ($env:STM32_CUBE_CLT_ROOT) { $env:STM32_CUBE_CLT_ROOT } elseif (Get-Command arm-none-eabi-gcc -ErrorAction SilentlyContinue) { Split-Path -Parent (Split-Path -Parent (Split-Path -Parent (Get-Command arm-none-eabi-gcc).Source)) } else { throw "Set STM32_CUBE_CLT_ROOT or add STM32CubeCLT GNU tools to PATH." }
    $cmake = Join-Path $cubeCltRoot 'CMake\bin\cmake.exe'
    $ninja = Join-Path $cubeCltRoot 'Ninja\bin\ninja.exe'
    $armBin = Join-Path $cubeCltRoot 'GNU-tools-for-STM32\bin'
    $objcopy = Join-Path $armBin 'arm-none-eabi-objcopy.exe'

    foreach ($tool in @(
        $cmake,
        $ninja,
        $objcopy,
        (Join-Path $armBin 'arm-none-eabi-gcc.exe'),
        (Join-Path $armBin '..\lib\gcc\arm-none-eabi\14.3.1\cc1.exe'),
        $toolchain,
        $linkerScript
    )) {
        if (-not (Test-Path -LiteralPath $tool -PathType Leaf)) {
            throw "U5 OTA application build component is missing: $tool"
        }
    }

    $env:PATH = "$armBin;" + $env:PATH
    if (-not $Incremental -and (Test-Path -LiteralPath $buildRoot -PathType Container)) {
        Get-ChildItem -LiteralPath $buildRoot -Force | Remove-Item -Recurse -Force
    }
    if (-not (Test-Path -LiteralPath $buildRoot -PathType Container)) {
        New-Item -ItemType Directory -Force -Path $buildRoot | Out-Null
    }

    $cotaArguments = @('-DCOMPANION_U5_COTA_INSTALL_ENABLED=OFF',
                       '-DCOMPANION_U5_COTA_PAIR_PROVISION=OFF')
    if (-not [string]::IsNullOrWhiteSpace($PublicKeyC)) {
        $resolvedPublicKeyC = [IO.Path]::GetFullPath($PublicKeyC)
        if (-not (Test-Path -LiteralPath $resolvedPublicKeyC -PathType Leaf)) {
            throw "MCUboot public-key table does not exist: $resolvedPublicKeyC"
        }
        $cotaArguments = @(
            '-DCOMPANION_U5_COTA_INSTALL_ENABLED=ON',
            '-DCOMPANION_U5_COTA_PAIR_PROVISION=OFF',
            "-DCOMPANION_MCUBOOT_PUBLIC_KEY_C=$resolvedPublicKeyC"
        )
    }

    if (-not [string]::IsNullOrWhiteSpace($PairCommissionPublicConfig)) {
        if ([string]::IsNullOrWhiteSpace($PublicKeyC) -or -not $UsbBoardOnly -or $FirstTrustCommissioning) {
            throw 'Pair maintenance requires the existing signing public key, USB scope and no first-Trust maintenance.'
        }
        $pairPublic = Get-Content -LiteralPath $PairCommissionPublicConfig -Raw | ConvertFrom-Json
        $required = @('schemaVersion','generation','s3Mac','u5Uid','keyId','hostRecipientPoint','bindingSha256')
        $actualNames = ($pairPublic.PSObject.Properties.Name | Sort-Object) -join ','
        $requiredNames = ($required | Sort-Object) -join ','
        if ($actualNames -cne $requiredNames -or
            $pairPublic.schemaVersion -ne 1 -or
            ($pairPublic.generation -isnot [int] -and $pairPublic.generation -isnot [long]) -or
            $pairPublic.generation -lt 1 -or $pairPublic.generation -gt [uint32]::MaxValue) {
            throw 'Pair maintenance requires the exact public config schema.'
        }
        $cotaArguments = @($cotaArguments | Where-Object { $_ -notlike '-DCOMPANION_U5_COTA_PAIR_PROVISION=*' })
        $cotaArguments += @('-DCOMPANION_U5_COTA_PAIR_PROVISION=ON',
                            "-DCOMPANION_U5_COTA_PAIR_GENERATION=$($pairPublic.generation)")
        foreach ($pin in @('HOST_PUBLIC:hostRecipientPoint:130','BINDING:bindingSha256:64',
                            'KEY_ID:keyId:16','S3_MAC:s3Mac:12','U5_UID:u5Uid:24')) {
            $fields = $pin.Split(':')
            $value = $pairPublic.($fields[1])
            if ($value -isnot [string] -or $value -cnotmatch ('^[0-9a-f]{' + $fields[2] + '}$')) {
                throw 'Pair maintenance requires exact lowercase public pins.'
            }
            $cotaArguments += "-DCOMPANION_U5_COTA_PAIR_$($fields[0])=$value"
        }
    }

    if ($FirstTrustCommissioning -and [string]::IsNullOrWhiteSpace($PublicKeyC)) {
        throw 'First Trust commissioning requires the existing MCUboot public key table.'
    }
    $commissionMode = if ($FirstTrustCommissioning) { 'ON' } else { 'OFF' }
    $usbMode = if ($UsbBoardOnly) { 'ON' } else { 'OFF' }
    $usbDesktopTofMode = if ($UsbDesktopTof) { 'ON' } else { 'OFF' }
    & $cmake -S $targetRoot -B $buildRoot -G Ninja "-DCMAKE_MAKE_PROGRAM=$ninja" `
        "-DCOMPANION_COTA_USB_BOARD_ONLY=$usbMode" `
        "-DCOMPANION_U5_USB_DESKTOP_TOF=$usbDesktopTofMode" `
        "-DCOMPANION_U5_COTA_FIRST_TRUST_COMMISSIONING=$commissionMode" `
        "-DCMAKE_TOOLCHAIN_FILE=$toolchain" "-DCOMPANION_LINKER_SCRIPT=$linkerScript" `
        "-DCMAKE_BUILD_TYPE=$Configuration" `
        '-DCOMPANION_VECTOR_TABLE_OFFSET=0x00020200UL' `
        '-DCOMPANION_U5_OTA_PRIMARY_BUILD=ON' `
        '-DCMAKE_EXPORT_COMPILE_COMMANDS=ON' '-Wno-dev' @cotaArguments 2>&1 | Tee-Object -FilePath $LogPath
    $code = $LASTEXITCODE
    if ($code -eq 0) {
        & $cmake --build $buildRoot --config $Configuration 2>&1 | Tee-Object -FilePath $LogPath -Append
        $code = $LASTEXITCODE
    }
    if ($code -ne 0) {
        throw "U5 OTA application build failed with exit code $code."
    }

    # Refresh the signing input even when Ninja has no work to do.
    $elf = Join-Path $buildRoot 'target.elf'
    $payload = Join-Path $buildRoot 'payload.bin'
    $temporaryPayload = Join-Path $buildRoot ('payload-' + [guid]::NewGuid().ToString('N') + '.tmp')
    try {
        & $objcopy -O binary $elf $temporaryPayload 2>&1 | Tee-Object -FilePath $LogPath -Append
        if ($LASTEXITCODE -ne 0 -or (Get-Item -LiteralPath $temporaryPayload).Length -eq 0) {
            throw 'U5 OTA signing payload extraction failed.'
        }
        [IO.File]::Move($temporaryPayload, $payload, $true)
    }
    finally {
        if (Test-Path -LiteralPath $temporaryPayload) {
            Remove-Item -LiteralPath $temporaryPayload
        }
    }
}
finally {
    Exit-WorkspaceLease -Lease $lease
}
