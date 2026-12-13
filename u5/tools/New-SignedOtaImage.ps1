[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string]$KeyPath,
    [Parameter(Mandatory = $true)][ValidatePattern('^\d+\.\d+\.\d+(\+\d+)?$')][string]$Version,
    [Parameter(Mandatory = $true)][ValidateRange(0, [uint32]::MaxValue)][uint32]$SecurityCounter,
    [ValidateSet('Upgrade', 'Factory')][string]$ImageKind = 'Upgrade',
    [string]$ElfPath,
    [string]$OutputPath
)

$ErrorActionPreference = 'Stop'
$integrationRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$u5Root = Join-Path $integrationRoot 'u5'
$resolvedKey = [IO.Path]::GetFullPath($KeyPath)
if ($resolvedKey.StartsWith($integrationRoot + [IO.Path]::DirectorySeparatorChar,
        [StringComparison]::OrdinalIgnoreCase)) {
    throw 'Signing private keys must remain outside the companion-core repository.'
}
if (-not (Test-Path -LiteralPath $resolvedKey -PathType Leaf)) {
    throw "Signing key does not exist: $resolvedKey"
}
if ([string]::IsNullOrWhiteSpace($ElfPath)) {
    $ElfPath = Join-Path $u5Root 'target\artifacts\ota-app-build\target.elf'
}
$resolvedElf = [IO.Path]::GetFullPath($ElfPath)
if (-not (Test-Path -LiteralPath $resolvedElf -PathType Leaf)) {
    throw "OTA application ELF does not exist: $resolvedElf"
}
if ([string]::IsNullOrWhiteSpace($OutputPath)) {
    $OutputPath = Join-Path $integrationRoot 'artifacts\u5\ota\u5-application-signed.bin'
}
$resolvedOutput = [IO.Path]::GetFullPath($OutputPath)
New-Item -ItemType Directory -Force -Path (Split-Path -Parent $resolvedOutput) | Out-Null

$tools = & (Join-Path $PSScriptRoot 'Initialize-McubootTools.ps1')
$python = $tools.Python
$env:PYTHONPATH = $tools.PythonPath
$imgtool = Join-Path $u5Root 'third_party\mcuboot-2.4.0\scripts\imgtool.py'
$objcopy = if ($env:STM32_CUBE_CLT_ROOT) { Join-Path $env:STM32_CUBE_CLT_ROOT 'GNU-tools-for-STM32\bin\arm-none-eabi-objcopy.exe' } else { (Get-Command arm-none-eabi-objcopy -ErrorAction Stop).Source }
if (-not (Test-Path -LiteralPath $objcopy -PathType Leaf)) {
    throw "CubeCLT objcopy is missing: $objcopy"
}

$rawPayload = [IO.Path]::ChangeExtension($resolvedOutput, '.payload.bin')
& $objcopy -O binary $resolvedElf $rawPayload
if ($LASTEXITCODE -ne 0) {
    throw "Unable to extract OTA application payload from $resolvedElf."
}

$arguments = @(
    '-3', $imgtool, 'sign', '--key', $resolvedKey, '--align', '16',
    '--max-align', '16', '--version', $Version, '--security-counter', $SecurityCounter,
    '--header-size', '0x200', '--pad-header', '--slot-size', '0xD0000'
)
if ($ImageKind -eq 'Factory') {
    $arguments += @('--pad', '--confirm')
}
$arguments += @($rawPayload, $resolvedOutput)
& $python @arguments
if ($LASTEXITCODE -ne 0) {
    throw "MCUboot imgtool signing failed with exit code $LASTEXITCODE."
}

& $python -3 $imgtool verify --key $resolvedKey $resolvedOutput
if ($LASTEXITCODE -ne 0) {
    throw 'MCUboot signed-image verification failed.'
}

[pscustomobject]@{
    ImageKind = $ImageKind
    Version = $Version
    SecurityCounter = $SecurityCounter
    ElfSha256 = (Get-FileHash -LiteralPath $resolvedElf -Algorithm SHA256).Hash.ToLowerInvariant()
    ImageSha256 = (Get-FileHash -LiteralPath $resolvedOutput -Algorithm SHA256).Hash.ToLowerInvariant()
    ImageBytes = (Get-Item -LiteralPath $resolvedOutput).Length
    OutputPath = $resolvedOutput
}
