[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string]$SourceConfig,
    [Parameter(Mandatory = $true)][string]$Overlay,
    [Parameter(Mandatory = $true)][string]$Output,
    [ValidateRange(1, 2147483647)][int]$CotaImageCounter = 1,
    [switch]$CotaFirstProvision,
    [switch]$CotaNvsPreserve,
    [switch]$CotaStorageWitness,
    [switch]$CotaStorageSnapshot,
    [string]$CotaSnapshotRecipient = '',
    [switch]$CotaFeKeyInstall,
    [string]$CotaFeInstallRecipient = '',
    [string]$CotaFeInstallBinding = '',
    [switch]$CotaNativeSecurity,
    [switch]$UsbBoardOnly,
    [string]$PairCommissionPublicConfig = '',
    [string]$CotaRemoteRelayUrl = '',
    [string]$CotaRemoteRelayNonce = '',
    [string]$ProjectRoot
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'Read-CotaPairPublicConfig.ps1')
$pairPublic = Read-CotaPairPublicConfig $PairCommissionPublicConfig
if ($CotaRemoteRelayUrl -ne '' -or $CotaRemoteRelayNonce -ne '') {
    if ($CotaRemoteRelayUrl -cnotmatch '^https://[a-z0-9]+(?:[.-][a-z0-9]+)*(?:/[A-Za-z0-9_-]+)*$' -or
        $CotaRemoteRelayUrl.Length -gt 192 -or $CotaRemoteRelayNonce -cnotmatch '^[0-9a-f]{32}$' -or
        -not $CotaNativeSecurity -or -not $UsbBoardOnly -or $null -ne $pairPublic -or
        $CotaFirstProvision -or $CotaNvsPreserve -or $CotaStorageWitness -or $CotaStorageSnapshot -or $CotaFeKeyInstall) {
        throw 'Remote relay requires public HTTPS URL/nonce and exclusive normal native USB release.'
    }
}
if ($null -ne $pairPublic -and (-not $CotaNativeSecurity -or -not $UsbBoardOnly -or
    $CotaFirstProvision -or $CotaNvsPreserve -or $CotaStorageWitness -or $CotaStorageSnapshot -or $CotaFeKeyInstall)) {
    throw 'Pair maintenance requires exclusive native USB release settings.'
}
if ($CotaFeKeyInstall -and (-not $CotaNvsPreserve -or -not $CotaStorageWitness -or
        $CotaStorageSnapshot -or $CotaFeInstallRecipient -cnotmatch '^04[0-9a-f]{128}$' -or
        $CotaFeInstallBinding -cnotmatch '^[0-9a-f]{64}$')) {
    throw 'FE key installer requires exclusive read-only maintenance, a public P256 recipient and approved custody binding.'
}
if (-not $CotaFeKeyInstall -and ($CotaFeInstallRecipient -ne '' -or $CotaFeInstallBinding -ne '')) {
    throw 'FE installer inputs require the explicit installer profile.'
}
if ($CotaStorageSnapshot -and (-not $CotaStorageWitness -or -not $CotaNvsPreserve -or
        $CotaSnapshotRecipient -cnotmatch '^04[0-9a-f]{128}$')) {
    throw 'Encrypted snapshot requires explicit read-only maintenance and a P256 public recipient.'
}
if (-not $CotaStorageSnapshot -and $CotaSnapshotRecipient -ne '') {
    throw 'Snapshot recipient is valid only for explicit encrypted snapshot maintenance.'
}
if ($CotaStorageWitness -and -not $CotaNvsPreserve) {
    throw 'Storage witness requires explicit NVS-preservation maintenance.'
}
if ($CotaNvsPreserve -and ($CotaFirstProvision -or $CotaNativeSecurity)) {
    throw 'NVS preservation cannot be combined with first provisioning or native security.'
}
$repositoryRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$targetRoot = if ([string]::IsNullOrWhiteSpace($ProjectRoot)) {
    $repositoryRoot
}
else {
    [IO.Path]::GetFullPath($ProjectRoot)
}
$repositoryPrefix = $repositoryRoot.TrimEnd('\') + '\'
if (-not [string]::Equals($targetRoot, $repositoryRoot, [StringComparison]::OrdinalIgnoreCase)) {
    $snapshotParent = [IO.Path]::GetFullPath((Split-Path -Parent $targetRoot))
    $allowedSnapshotParent = [IO.Path]::GetFullPath((Join-Path $repositoryRoot '.pio'))
    if (-not [string]::Equals($snapshotParent, $allowedSnapshotParent, [StringComparison]::OrdinalIgnoreCase) -or
        (Split-Path -Leaf $targetRoot) -notmatch '^cota-release-source-[A-Za-z0-9._-]+$' -or
        -not $targetRoot.StartsWith($repositoryPrefix, [StringComparison]::OrdinalIgnoreCase) -or
        -not (Test-Path -LiteralPath (Join-Path $targetRoot 'platformio.ini') -PathType Leaf)) {
        throw "Refusing COTA release project root outside the repository or its isolated snapshots: $targetRoot"
    }
}
$targetItem = Get-Item -LiteralPath $targetRoot -Force -ErrorAction Stop
if (-not $targetItem.PSIsContainer -or
    ($targetItem.Attributes -band [IO.FileAttributes]::ReparsePoint) -ne 0) {
    throw "Refusing invalid or reparse-point COTA release project root: $targetRoot"
}
$generatedRoot = [IO.Path]::GetFullPath((Join-Path $targetRoot '.pio\config'))
$sourcePath = [IO.Path]::GetFullPath($SourceConfig)
$overlayPath = [IO.Path]::GetFullPath($Overlay)
$outputPath = [IO.Path]::GetFullPath($Output)
$expectedOutputPath = [IO.Path]::GetFullPath((Join-Path $generatedRoot 'sdkconfig.cota-release'))
$outputParent = [IO.Path]::GetFullPath((Split-Path -Parent $outputPath))
$outputLeaf = Split-Path -Leaf $outputPath
$isContractOutput = [string]::Equals($outputParent, $generatedRoot, [StringComparison]::OrdinalIgnoreCase) -and
    $outputLeaf -match '^sdkconfig\.cota-release-contract-[0-9a-f]{32}$'
if ($sourcePath -ne (Join-Path $targetRoot 'sdkconfig.telesky-esp32-s3') -or
    $overlayPath -ne (Join-Path $targetRoot 'sdkconfig.cota-release.defaults') -or
    (-not [string]::Equals($outputPath, $expectedOutputPath, [StringComparison]::OrdinalIgnoreCase) -and
        -not $isContractOutput)) {
    throw 'Refusing sdkconfig paths outside the declared S3 release profile.'
}
foreach ($path in @($sourcePath, $overlayPath)) {
    if (-not (Test-Path -LiteralPath $path -PathType Leaf)) {
        throw "Required release configuration input was not found: $path"
    }
}

function Get-SdkconfigEntry([string]$Line) {
    if ($Line -match '^CONFIG_([A-Z0-9_]+)=(.*)$') {
        return [pscustomobject]@{ Name = $Matches[1]; Value = $Matches[2]; Line = $Line }
    }
    if ($Line -match '^# CONFIG_([A-Z0-9_]+) is not set$') {
        return [pscustomobject]@{ Name = $Matches[1]; Value = '<unset>'; Line = $Line }
    }
    return $null
}

$overrides = @{}
foreach ($line in [IO.File]::ReadAllLines($overlayPath)) {
    if ([string]::IsNullOrWhiteSpace($line)) { continue }
    $entry = Get-SdkconfigEntry $line
    if ($null -eq $entry -or $entry.Name -notin @('SECURE_BOOT', 'SECURE_BOOT_BUILD_SIGNED_BINARIES')) {
        throw "Unsupported COTA release sdkconfig override: $line"
    }
    if ($overrides.ContainsKey($entry.Name)) { throw "Duplicate sdkconfig override: $($entry.Name)" }
    $overrides[$entry.Name] = $entry
}
if ($overrides.Count -ne 2 -or $overrides['SECURE_BOOT'].Value -ne 'y' -or
    $overrides['SECURE_BOOT_BUILD_SIGNED_BINARIES'].Value -ne '<unset>') {
    throw 'COTA release requires Secure Boot v2 support with private-key signing disabled in the build.'
}
$overrides['COMPANION_COTA_IMAGE_COUNTER'] = [pscustomobject]@{
    Name = 'COMPANION_COTA_IMAGE_COUNTER'
    Value = [string]$CotaImageCounter
    Line = "CONFIG_COMPANION_COTA_IMAGE_COUNTER=$CotaImageCounter"
}
$overrides['COMPANION_COTA_REMOTE_RELAY_URL'] = [pscustomobject]@{
    Name='COMPANION_COTA_REMOTE_RELAY_URL'; Value='"'+$CotaRemoteRelayUrl+'"';
    Line='CONFIG_COMPANION_COTA_REMOTE_RELAY_URL="'+$CotaRemoteRelayUrl+'"'
}
$overrides['COMPANION_COTA_REMOTE_RELAY_NONCE'] = [pscustomobject]@{
    Name='COMPANION_COTA_REMOTE_RELAY_NONCE'; Value='"'+$CotaRemoteRelayNonce+'"';
    Line='CONFIG_COMPANION_COTA_REMOTE_RELAY_NONCE="'+$CotaRemoteRelayNonce+'"'
}
$overrides['COMPANION_COTA_FIRST_PROVISION'] = [pscustomobject]@{
    Name = 'COMPANION_COTA_FIRST_PROVISION'
    Value = if ($CotaFirstProvision) { 'y' } else { '<unset>' }
    Line = if ($CotaFirstProvision) { 'CONFIG_COMPANION_COTA_FIRST_PROVISION=y' } else { '# CONFIG_COMPANION_COTA_FIRST_PROVISION is not set' }
}
$overrides['COMPANION_COTA_USB_BOARD_ONLY'] = [pscustomobject]@{
    Name = 'COMPANION_COTA_USB_BOARD_ONLY'
    Value = if ($UsbBoardOnly) { 'y' } else { '<unset>' }
    Line = if ($UsbBoardOnly) { 'CONFIG_COMPANION_COTA_USB_BOARD_ONLY=y' } else { '# CONFIG_COMPANION_COTA_USB_BOARD_ONLY is not set' }
}
$overrides['COMPANION_COTA_NVS_PRESERVE'] = [pscustomobject]@{
    Name = 'COMPANION_COTA_NVS_PRESERVE'
    Value = if ($CotaNvsPreserve) { 'y' } else { '<unset>' }
    Line = if ($CotaNvsPreserve) { 'CONFIG_COMPANION_COTA_NVS_PRESERVE=y' } else { '# CONFIG_COMPANION_COTA_NVS_PRESERVE is not set' }
}

$overrides['COMPANION_COTA_STORAGE_WITNESS'] = [pscustomobject]@{
    Name = 'COMPANION_COTA_STORAGE_WITNESS'
    Value = if ($CotaStorageWitness) { 'y' } else { '<unset>' }
    Line = if ($CotaStorageWitness) { 'CONFIG_COMPANION_COTA_STORAGE_WITNESS=y' } else { '# CONFIG_COMPANION_COTA_STORAGE_WITNESS is not set' }
}
foreach ($entry in @(
    [pscustomobject]@{ Name = 'COMPANION_COTA_STORAGE_SNAPSHOT'; Value = if ($CotaStorageSnapshot) { 'y' } else { '<unset>' } },
    [pscustomobject]@{ Name = 'COMPANION_COTA_SNAPSHOT_RECIPIENT'; Value = '"' + $CotaSnapshotRecipient + '"' },
    [pscustomobject]@{ Name = 'COMPANION_COTA_FE_KEY_INSTALL'; Value = if ($CotaFeKeyInstall) { 'y' } else { '<unset>' } },
    [pscustomobject]@{ Name = 'COMPANION_COTA_FE_INSTALL_RECIPIENT'; Value = '"' + $CotaFeInstallRecipient + '"' },
    [pscustomobject]@{ Name = 'COMPANION_COTA_FE_INSTALL_BINDING'; Value = '"' + $CotaFeInstallBinding + '"' }
)) {
    $overrides[$entry.Name] = [pscustomobject]@{
        Name = $entry.Name; Value = $entry.Value
        Line = if ($entry.Value -eq '<unset>') { "# CONFIG_$($entry.Name) is not set" } else { "CONFIG_$($entry.Name)=$($entry.Value)" }
    }
}
if ($CotaFeKeyInstall) {
    # Pre-FE commissioning secrets must remain in internal DRAM, including
    # transient ECDH allocations. The ordinary product's PSRAM mode is retained.
    foreach ($entry in @(
        [pscustomobject]@{ Name = 'MBEDTLS_INTERNAL_MEM_ALLOC'; Value = 'y' },
        [pscustomobject]@{ Name = 'MBEDTLS_EXTERNAL_MEM_ALLOC'; Value = '<unset>' },
        [pscustomobject]@{ Name = 'MBEDTLS_DEFAULT_MEM_ALLOC'; Value = '<unset>' },
        [pscustomobject]@{ Name = 'MBEDTLS_CUSTOM_MEM_ALLOC'; Value = '<unset>' },
        [pscustomobject]@{ Name = 'MBEDTLS_IRAM_8BIT_MEM_ALLOC'; Value = '<unset>' }
    )) {
        $overrides[$entry.Name] = [pscustomobject]@{
            Name = $entry.Name; Value = $entry.Value
            Line = if ($entry.Value -eq '<unset>') { "# CONFIG_$($entry.Name) is not set" } else { "CONFIG_$($entry.Name)=$($entry.Value)" }
        }
    }
}
if ($CotaNvsPreserve) {
    # This app runs before native commissioning. SDK startup executes before
    # app_main and must not inherit the Secure Boot ROM-download choice.
    $preserveSettings = [ordered]@{
        SECURE_BOOT = '<unset>'
        SECURE_BOOT_V2_ENABLED = '<unset>'
        SECURE_SIGNED_APPS_NO_SECURE_BOOT = '<unset>'
        SECURE_SIGNED_ON_UPDATE_NO_SECURE_BOOT = '<unset>'
        SECURE_SIGNED_ON_BOOT_NO_SECURE_BOOT = '<unset>'
        SECURE_ENABLE_SECURE_ROM_DL_MODE = '<unset>'
        SECURE_DISABLE_ROM_DL_MODE = '<unset>'
        SECURE_INSECURE_ALLOW_DL_MODE = '<unset>'
        SECURE_FLASH_CHECK_ENC_EN_IN_APP = '<unset>'
        BOOTLOADER_APP_ANTI_ROLLBACK = '<unset>'
        APP_ANTI_ROLLBACK = '<unset>'
        BOOT_ROM_LOG_ALWAYS_ON = 'y'
        BOOT_ROM_LOG_ALWAYS_OFF = '<unset>'
        BOOT_ROM_LOG_ON_GPIO_HIGH = '<unset>'
        BOOT_ROM_LOG_ON_GPIO_LOW = '<unset>'
        ESP32_DISABLE_BASIC_ROM_CONSOLE = '<unset>'
    }
    foreach ($name in $preserveSettings.Keys) {
        $value = [string]$preserveSettings[$name]
        $overrides[$name] = [pscustomobject]@{
            Name = $name; Value = $value
            Line = if ($value -eq '<unset>') { "# CONFIG_$name is not set" } else { "CONFIG_$name=$value" }
        }
    }
}

if ($CotaNativeSecurity) {
    # Explicit deployment input, never an implicit change to desktop defaults.
    # Kconfig regenerates this input; the build also checks its actual outputs.
    $nativeSettings = [ordered]@{
        # The full native app cannot reserve the board template's 96KiB at
        # startup. Keep IDF's 32KiB protected pool for DMA and task stacks.
        SPIRAM_MALLOC_RESERVE_INTERNAL = '32768'
        SECURE_BOOT_V2_ENABLED = 'y'
        SECURE_BOOT_V2_RSA_ENABLED = 'y'
        SECURE_SIGNED_APPS_RSA_SCHEME = 'y'
        SECURE_FLASH_ENC_ENABLED = 'y'
        FLASH_ENCRYPTION_ENABLED = 'y' # sdkconfig.rename compatibility
        SECURE_FLASH_ENCRYPTION_AES128 = 'y'
        SECURE_FLASH_ENCRYPTION_AES256 = '<unset>'
        SECURE_FLASH_ENCRYPTION_MODE_RELEASE = 'y'
        SECURE_FLASH_ENCRYPTION_MODE_DEVELOPMENT = '<unset>'
        SECURE_FLASH_CHECK_ENC_EN_IN_APP = 'y'
        NVS_ENCRYPTION = 'y'
        NVS_SEC_KEY_PROTECT_USING_FLASH_ENC = 'y'
        NVS_SEC_KEY_PROTECT_USING_HMAC = '<unset>'
        SECURE_ROM_DL_MODE_ENABLED = 'y'
        SECURE_ENABLE_SECURE_ROM_DL_MODE = 'y'
        SECURE_DISABLE_ROM_DL_MODE = '<unset>'
        SECURE_INSECURE_ALLOW_DL_MODE = '<unset>'
        ESPTOOLPY_NO_STUB = 'y'
        BOOTLOADER_APP_ROLLBACK_ENABLE = 'y'
        BOOTLOADER_APP_ANTI_ROLLBACK = '<unset>'
        APP_ANTI_ROLLBACK = '<unset>'
        EFUSE_VIRTUAL = '<unset>'
        SECURE_BOOT_INSECURE = '<unset>'
        SECURE_BOOT_ALLOW_JTAG = '<unset>'
        SECURE_BOOT_ALLOW_UNUSED_DIGEST_SLOTS = '<unset>'
        SECURE_BOOT_ALLOW_SHORT_APP_PARTITION = '<unset>'
        SECURE_BOOT_V2_ALLOW_EFUSE_RD_DIS = '<unset>'
        SECURE_BOOT_SKIP_WRITE_PROTECTION_SCA = '<unset>'
        SECURE_FLASH_UART_BOOTLOADER_ALLOW_ENC = '<unset>'
        SECURE_FLASH_UART_BOOTLOADER_ALLOW_DEC = '<unset>'
        SECURE_FLASH_UART_BOOTLOADER_ALLOW_CACHE = '<unset>'
        SECURE_FLASH_SKIP_WRITE_PROTECTION_CACHE = '<unset>'
        BOOTLOADER_COMPILER_OPTIMIZATION_SIZE = 'y'
        BOOTLOADER_LOG_LEVEL_ERROR = 'y'
        BOOTLOADER_LOG_LEVEL_NONE = '<unset>'
        BOOTLOADER_LOG_LEVEL_WARN = '<unset>'
        BOOTLOADER_LOG_LEVEL_INFO = '<unset>'
        BOOTLOADER_LOG_LEVEL_DEBUG = '<unset>'
        BOOTLOADER_LOG_LEVEL_VERBOSE = '<unset>'
        BOOTLOADER_LOG_LEVEL = '1'
        # IDF 5.5 requires the application and bootloader log versions to agree.
        # Only bootloader formats move to ELF-backed binary logging; app logs
        # keep their existing text mode and severity. No checks are disabled.
        LOG_VERSION_1 = '<unset>'
        LOG_VERSION_2 = 'y'
        BOOTLOADER_LOG_VERSION_1 = '<unset>'
        BOOTLOADER_LOG_VERSION_2 = 'y'
        BOOTLOADER_LOG_MODE_TEXT = '<unset>'
        BOOTLOADER_LOG_MODE_TEXT_EN = '<unset>'
        BOOTLOADER_LOG_MODE_BINARY = 'y'
        BOOTLOADER_LOG_MODE_BINARY_EN = 'y'
    }
    foreach ($name in $nativeSettings.Keys) {
        $value = [string]$nativeSettings[$name]
        $overrides[$name] = [pscustomobject]@{
            Name = $name; Value = $value
            Line = if ($value -eq '<unset>') { "# CONFIG_$name is not set" } else { "CONFIG_$name=$value" }
        }
    }
}

$pairSettings = Get-CotaPairPublicSettings $pairPublic
if ($null -ne $pairPublic) {
    $pairSettings['SECURE_SIGNED_ON_UPDATE'] = 'y'
    # UART logs remain available; native USB belongs only to the binary owner.
    foreach ($name in @('ESP_CONSOLE_UART_DEFAULT','ESP_CONSOLE_UART','ESP_CONSOLE_SECONDARY_NONE')) { $pairSettings[$name] = 'y' }
    foreach ($name in @('ESP_CONSOLE_USB_CDC','ESP_CONSOLE_USB_SERIAL_JTAG','ESP_CONSOLE_SECONDARY_USB_SERIAL_JTAG','ESP_CONSOLE_USB_SERIAL_JTAG_ENABLED','ESP_CONSOLE_UART_CUSTOM','ESP_CONSOLE_NONE')) { $pairSettings[$name] = '<unset>' }
}
foreach ($name in $pairSettings.Keys) {
    $value = $pairSettings[$name]
    $overrides[$name] = [pscustomobject]@{ Name = $name; Value = $value
        Line = if ($value -eq '<unset>') { "# CONFIG_$name is not set" } else { "CONFIG_$name=$value" } }
}
$lines = [Collections.Generic.List[string]]::new()
$written = @{}
foreach ($line in [IO.File]::ReadAllLines($sourcePath)) {
    $entry = Get-SdkconfigEntry $line
    if ($null -ne $entry -and $overrides.ContainsKey($entry.Name)) {
        if (-not $written.ContainsKey($entry.Name)) {
            $lines.Add([string]$overrides[$entry.Name].Line)
            $written[$entry.Name] = $true
        }
        continue
    }
    $lines.Add($line)
}
foreach ($name in ($overrides.Keys | Sort-Object)) {
    if (-not $written.ContainsKey($name)) { $lines.Add([string]$overrides[$name].Line) }
}

$effective = @{}
foreach ($line in $lines) {
    $entry = Get-SdkconfigEntry $line
    if ($null -ne $entry) { $effective[$entry.Name] = $entry.Value }
}
$expectedSecureBoot = if ($CotaNvsPreserve) { '<unset>' } else { 'y' }
if ($effective['SECURE_BOOT'] -ne $expectedSecureBoot -or
    $effective['SECURE_BOOT_V2_RSA_SUPPORTED'] -ne 'y' -or
    $effective['SECURE_BOOT_V2_PREFERRED'] -ne 'y' -or
    $effective['SECURE_BOOT_BUILD_SIGNED_BINARIES'] -ne '<unset>' -or
    $effective['COMPANION_COTA_IMAGE_COUNTER'] -ne [string]$CotaImageCounter -or
    $effective['COMPANION_COTA_USB_BOARD_ONLY'] -ne $(if ($UsbBoardOnly) { 'y' } else { '<unset>' })) {
    throw 'Effective COTA release security settings do not match the approved profile.'
}
if (-not $CotaNativeSecurity -and
    ($effective['FLASH_ENCRYPTION_ENABLED'] -ne '<unset>' -or
        $effective['SECURE_FLASH_ENC_ENABLED'] -ne '<unset>')) {
    throw 'Effective COTA release security settings do not match the approved desktop-only profile.'
}
if ($CotaNvsPreserve -and ($effective['NVS_ENCRYPTION'] -ne 'y' -or
        $effective['NVS_SEC_KEY_PROTECT_USING_HMAC'] -ne 'y' -or
        $effective['NVS_SEC_HMAC_EFUSE_KEY_ID'] -ne '0')) {
    throw 'NVS preservation requires the existing HMAC KEY0 NVS configuration.'
}
if ($CotaNvsPreserve) {
    foreach ($name in $preserveSettings.Keys) {
        if ($effective[$name] -ne $preserveSettings[$name]) { throw "Maintenance startup setting mismatch: $name" }
    }
}
if ($CotaNativeSecurity) {
    foreach ($name in $nativeSettings.Keys) {
        if ($effective[$name] -ne $nativeSettings[$name]) { throw "Native security setting mismatch: $name" }
    }
}
if ($effective.ContainsKey('SECURE_BOOT_SIGNING_KEY') -and
    $effective['SECURE_BOOT_SIGNING_KEY'] -notin @('<unset>', '""')) {
    throw 'Private signing key references are not allowed in the isolated COTA build.'
}

if (Test-Path -LiteralPath $generatedRoot -PathType Container) {
    $generatedItem = Get-Item -LiteralPath $generatedRoot -Force
    if (($generatedItem.Attributes -band [IO.FileAttributes]::ReparsePoint) -ne 0) {
        throw "Refusing reparse-point release config directory: $generatedRoot"
    }
}
New-Item -ItemType Directory -Force -Path $generatedRoot | Out-Null
if (Test-Path -LiteralPath $outputPath -PathType Leaf) {
    $outputItem = Get-Item -LiteralPath $outputPath -Force
    if (($outputItem.Attributes -band [IO.FileAttributes]::ReparsePoint) -ne 0) {
        throw "Refusing reparse-point release config file: $outputPath"
    }
}
[IO.File]::WriteAllLines($outputPath, $lines, [Text.UTF8Encoding]::new($false))
$hash = (Get-FileHash -LiteralPath $outputPath -Algorithm SHA256).Hash.ToLowerInvariant()
Write-Output "COTA_RELEASE_SDKCONFIG=$outputPath"
Write-Output "COTA_RELEASE_IMAGE_COUNTER=$CotaImageCounter"
Write-Output "COTA_FIRST_PROVISION=$($CotaFirstProvision.IsPresent.ToString().ToLowerInvariant())"
Write-Output "COTA_NVS_PRESERVE=$($CotaNvsPreserve.IsPresent.ToString().ToLowerInvariant())"
Write-Output "COTA_STORAGE_SNAPSHOT=$($CotaStorageSnapshot.IsPresent.ToString().ToLowerInvariant())"
Write-Output "COTA_FE_KEY_INSTALL=$($CotaFeKeyInstall.IsPresent.ToString().ToLowerInvariant())"
Write-Output "COTA_NATIVE_SECURITY=$($CotaNativeSecurity.IsPresent.ToString().ToLowerInvariant())"
Write-Output "COTA_USB_BOARD_ONLY=$($UsbBoardOnly.IsPresent.ToString().ToLowerInvariant())"
Write-Output "COTA_RELEASE_SDKCONFIG_SHA256=$hash"
