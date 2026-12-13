[CmdletBinding()]
param(
    [string]$SdkconfigPath = (Join-Path $PSScriptRoot '..\sdkconfig.telesky-esp32-s3'),
    [int]$RequiredAlwaysInternalBytes = 0
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

if ($RequiredAlwaysInternalBytes -ne 0) {
    throw 'This A/B contract is pinned to the official ESP-Claw ALWAYSINTERNAL value of zero.'
}
if (-not (Test-Path -LiteralPath $SdkconfigPath -PathType Leaf)) {
    throw "S3 sdkconfig was not found: $SdkconfigPath"
}

$config = Get-Content -LiteralPath $SdkconfigPath
$alwaysInternal = $config |
    Where-Object { $_ -match '^CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL=\d+$' } |
    Select-Object -First 1
if ($null -eq $alwaysInternal -or $alwaysInternal -notmatch '^CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL=(\d+)$') {
    throw 'CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL is missing from the active S3 sdkconfig.'
}
$actualAlwaysInternalBytes = [int]$Matches[1]

if ($config -notcontains 'CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC=y') {
    throw 'The controlled experiment requires the existing mbedTLS external-memory policy to remain enabled.'
}
if ($config -notcontains '# CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP is not set') {
    throw 'The controlled experiment requires Wi-Fi/LwIP PSRAM allocation to remain disabled as a separate untreated variable.'
}
if ($actualAlwaysInternalBytes -ne $RequiredAlwaysInternalBytes) {
    throw "S3 internal allocation A/B contract failed: actual=$actualAlwaysInternalBytes required=$RequiredAlwaysInternalBytes; mbedTLS external memory and Wi-Fi/LwIP policy are intentionally held constant."
}

Write-Output "PASS: CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL=$actualAlwaysInternalBytes matches pinned ESP-Claw; mbedTLS external memory is enabled and Wi-Fi/LwIP PSRAM allocation remains untreated."
