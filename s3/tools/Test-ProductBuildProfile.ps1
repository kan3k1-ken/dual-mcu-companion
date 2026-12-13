[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$targetRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$platformIoPath = Join-Path $targetRoot 'platformio.ini'
$buildWrapperPath = Join-Path $PSScriptRoot 'Invoke-Build.ps1'
$expectedEnvironment = 'telesky-esp32-s3-v1'

function Get-PlatformIoDefaultEnvironment([string]$Path) {
    $inPlatformSection = $false
    foreach ($line in Get-Content -LiteralPath $Path) {
        if ($line -match '^\s*\[platformio\]\s*$') {
            $inPlatformSection = $true
            continue
        }
        if ($inPlatformSection -and $line -match '^\s*\[') {
            break
        }
        if ($inPlatformSection -and $line -match '^\s*default_envs\s*=\s*(?<value>[^\s;]+)') {
            return $Matches.value
        }
    }
    return $null
}

$platformIoDefault = Get-PlatformIoDefaultEnvironment $platformIoPath
if ($platformIoDefault -ne $expectedEnvironment) {
    throw "S3 PlatformIO default_envs must be '$expectedEnvironment'; observed '$platformIoDefault'."
}

$platformIoContent = Get-Content -LiteralPath $platformIoPath -Raw
if ($platformIoContent -notmatch "(?ms)^\[env:$([regex]::Escape($expectedEnvironment))\]\s*.*?^\s*build_flags\s*=\s*.*?^\s*-DCOMPANION_S3_PRODUCT_AUDIO_ENABLED=1\s*$") {
    throw "S3 V1 environment '$expectedEnvironment' must explicitly enable COMPANION_S3_PRODUCT_AUDIO_ENABLED."
}

$buildWrapperContent = Get-Content -LiteralPath $buildWrapperPath -Raw
if ($buildWrapperContent -notmatch ('\[string\]\$Environment\s*=\s*''' +
                                     [regex]::Escape($expectedEnvironment) + "'")) {
    throw "Invoke-Build.ps1 must default -Environment to '$expectedEnvironment'."
}

Write-Output "S3 product build profile defaults to $expectedEnvironment with product audio enabled."
