[CmdletBinding()]
param(
    [string]$LogPath,
    [string]$ProjectRoot,
    [string]$BuildRoot,
    [string]$ExpectedSourceCommit,
    [ValidateRange(1, 2147483647)][int]$CotaImageCounter = 2,
    [switch]$CotaStorageWitness,
    [switch]$CotaStorageSnapshot,
    [string]$CotaSnapshotRecipient = '',
    [switch]$CotaFeKeyInstall,
    [string]$CotaFeInstallRecipient = '',
    [string]$CotaFeInstallBinding = '',
    [string]$ReportPath
)
$ErrorActionPreference = 'Stop'
$preserveStartupDisabled = @(
    'SECURE_BOOT', 'SECURE_BOOT_V2_ENABLED', 'SECURE_SIGNED_APPS_NO_SECURE_BOOT',
    'SECURE_SIGNED_ON_UPDATE_NO_SECURE_BOOT', 'SECURE_SIGNED_ON_BOOT_NO_SECURE_BOOT',
    'SECURE_ENABLE_SECURE_ROM_DL_MODE', 'SECURE_DISABLE_ROM_DL_MODE',
    'SECURE_INSECURE_ALLOW_DL_MODE', 'SECURE_FLASH_CHECK_ENC_EN_IN_APP',
    'BOOTLOADER_APP_ANTI_ROLLBACK', 'APP_ANTI_ROLLBACK',
    'BOOT_ROM_LOG_ALWAYS_OFF', 'BOOT_ROM_LOG_ON_GPIO_HIGH', 'BOOT_ROM_LOG_ON_GPIO_LOW',
    'ESP32_DISABLE_BASIC_ROM_CONSOLE'
)

function Get-PreserveConfig([string]$Path, [switch]$Header) {
    $values = @{}
    foreach ($line in [IO.File]::ReadAllLines($Path)) {
        $name = $null; $value = $null
        if ($Header -and $line -match '^#define CONFIG_([A-Z0-9_]+) (.+)$') {
            $name = $Matches[1]; $value = $Matches[2]
            if ($value -eq '1' -and $name -notin @('COMPANION_COTA_IMAGE_COUNTER', 'NVS_SEC_HMAC_EFUSE_KEY_ID')) { $value = 'y' }
        } elseif (-not $Header -and $line -match '^CONFIG_([A-Z0-9_]+)=(.*)$') {
            $name = $Matches[1]; $value = $Matches[2]
        } elseif (-not $Header -and $line -match '^# CONFIG_([A-Z0-9_]+) is not set$') {
            $name = $Matches[1]; $value = '<unset>'
        }
        if ($null -ne $name) {
            if ($values.ContainsKey($name)) { throw "Duplicate preservation config: $name" }
            $values[$name] = $value
        }
    }
    return $values
}
function Assert-PreserveStartupConfig([hashtable]$Values) {
    foreach ($name in $preserveStartupDisabled) {
        if ($Values.ContainsKey($name) -and $Values[$name] -notin @('<unset>', 'n')) {
            throw "Preservation must disable CONFIG_$name before SDK startup"
        }
    }
    if ($Values['BOOT_ROM_LOG_ALWAYS_ON'] -ne 'y') {
        throw 'Preservation must retain the default ROM log scheme without automatic eFuse writes.'
    }
}
function Assert-PreserveConfig([hashtable]$Values, [int]$Counter) {
    Assert-PreserveStartupConfig $Values
    foreach ($name in @('COMPANION_COTA_NVS_PRESERVE', 'NVS_ENCRYPTION', 'NVS_SEC_KEY_PROTECT_USING_HMAC')) {
        if ($Values[$name] -ne 'y') { throw "Preservation must enable CONFIG_$name" }
    }
    foreach ($name in @('COMPANION_COTA_FIRST_PROVISION', 'SECURE_FLASH_ENC_ENABLED', 'FLASH_ENCRYPTION_ENABLED',
        'NVS_SEC_KEY_PROTECT_USING_FLASH_ENC', 'EFUSE_VIRTUAL', 'SECURE_BOOT_BUILD_SIGNED_BINARIES')) {
        if ($Values.ContainsKey($name) -and $Values[$name] -notin @('<unset>', 'n')) { throw "Preservation must disable CONFIG_$name" }
    }
    if ($Values['NVS_SEC_HMAC_EFUSE_KEY_ID'] -ne '0' -or $Values['COMPANION_COTA_IMAGE_COUNTER'] -ne [string]$Counter) {
        throw 'Preservation must use existing HMAC KEY0 and the selected nonzero counter.'
    }
    if ($Values.ContainsKey('SECURE_BOOT_SIGNING_KEY') -and $Values['SECURE_BOOT_SIGNING_KEY'] -notin @('<unset>', '""')) {
        throw 'Preservation build must not contain a private signing reference.'
    }
}
function Assert-FeInstallConfig([hashtable]$Values) {
    if (($Values['COMPANION_COTA_FE_KEY_INSTALL'] -eq 'y') -ne $CotaFeKeyInstall.IsPresent) {
        throw 'Actual FE key installation selection differs from the explicit build mode.'
    }
    if ($CotaFeKeyInstall) {
        if (-not $CotaStorageWitness -or $CotaStorageSnapshot -or
            $CotaFeInstallRecipient -cnotmatch '^04[0-9a-f]{128}$' -or
            $CotaFeInstallBinding -cnotmatch '^[0-9a-f]{64}$' -or
            $Values['COMPANION_COTA_FE_INSTALL_RECIPIENT'] -ne ('"' + $CotaFeInstallRecipient + '"') -or
            $Values['COMPANION_COTA_FE_INSTALL_BINDING'] -ne ('"' + $CotaFeInstallBinding + '"')) {
            throw 'Actual installer public recipient/custody binding or exclusive maintenance selection differs.'
        }
        foreach ($symbol in @('MBEDTLS_GCM_C', 'MBEDTLS_ECDH_C', 'MBEDTLS_HKDF_C', 'MBEDTLS_ECP_DP_SECP256R1_ENABLED')) {
            if ($Values[$symbol] -ne 'y') { throw "Installer requires CONFIG_$symbol" }
        }
        if ($Values['MBEDTLS_INTERNAL_MEM_ALLOC'] -ne 'y' -or $Values['MBEDTLS_EXTERNAL_MEM_ALLOC'] -eq 'y') {
            throw 'Pre-FE installer secrets require internal DRAM crypto allocation.'
        }
    } else {
        foreach ($symbol in @('COMPANION_COTA_FE_INSTALL_RECIPIENT', 'COMPANION_COTA_FE_INSTALL_BINDING')) {
            if ($Values.ContainsKey($symbol) -and $Values[$symbol] -notin @('""', '<unset>')) {
                throw 'Installer recipient/binding leaked into a different maintenance mode.'
            }
        }
    }
}

if (-not [string]::IsNullOrWhiteSpace($BuildRoot)) {
    $project = [IO.Path]::GetFullPath($ProjectRoot)
    $build = [IO.Path]::GetFullPath($BuildRoot)
    if ($ExpectedSourceCommit -notmatch '^[0-9a-f]{40}$' -or
        $build -ne [IO.Path]::GetFullPath((Join-Path $project '.pio\build\telesky-esp32-s3-v1-release'))) {
        throw 'Preservation inspection requires exact source identity and its selected release build directory.'
    }
    $config = Join-Path $project '.pio\config\sdkconfig.cota-release'
    $header = Join-Path $build 'config\sdkconfig.h'
    $json = Join-Path $build 'config\sdkconfig.json'
    $bin = Join-Path $build 'firmware.bin'
    $elf = Join-Path $build 'firmware.elf'
    $bootHeader = Join-Path $build 'bootloader\config\sdkconfig.h'
    $cache = Join-Path $build 'CMakeCache.txt'
    $commands = Join-Path $build 'compile_commands.json'
    $main = Join-Path $project 'target\main.c'
    $implementation = Join-Path $project 'target\cota_nvs_preserve.c'
    $startupObject = Join-Path $build 'efuse\src\esp_efuse_startup.c.o'
    $efuseArchive = Join-Path $build 'esp-idf\efuse\libefuse.a'
    $map = Join-Path $build 's3.map'
    $paths = @($config, $header, $json, $bin, $elf, $bootHeader, $cache, $commands, $main, $implementation,
        $startupObject, $efuseArchive, $map)
    foreach ($path in $paths) { if (-not (Test-Path -LiteralPath $path -PathType Leaf)) { throw "Preservation output missing: $path" } }
    Assert-PreserveConfig (Get-PreserveConfig $config) $CotaImageCounter
    Assert-PreserveConfig (Get-PreserveConfig $header -Header) $CotaImageCounter
    $witnessValues = Get-PreserveConfig $header -Header
    Assert-FeInstallConfig $witnessValues
    if (($witnessValues['COMPANION_COTA_STORAGE_WITNESS'] -eq 'y') -ne $CotaStorageWitness.IsPresent) {
        throw 'Actual storage witness selection differs from the explicit build mode.'
    }
    if (($witnessValues['COMPANION_COTA_STORAGE_SNAPSHOT'] -eq 'y') -ne $CotaStorageSnapshot.IsPresent) {
        throw 'Actual encrypted snapshot selection differs from the explicit build mode.'
    }
    if ($CotaStorageSnapshot) {
        if (-not $CotaStorageWitness -or $CotaSnapshotRecipient -cnotmatch '^04[0-9a-f]{128}$' -or
            $witnessValues['COMPANION_COTA_SNAPSHOT_RECIPIENT'] -ne ('"' + $CotaSnapshotRecipient + '"')) {
            throw 'Actual encrypted snapshot recipient/config binding failed.'
        }
        foreach ($symbol in @('MBEDTLS_GCM_C', 'MBEDTLS_ECDH_C', 'MBEDTLS_HKDF_C', 'MBEDTLS_ECP_DP_SECP256R1_ENABLED')) {
            if ($witnessValues[$symbol] -ne 'y') { throw "Snapshot requires CONFIG_$symbol" }
        }
    }
    $jsonValues = @{}
    foreach ($property in (Get-Content -Raw -LiteralPath $json | ConvertFrom-Json).PSObject.Properties) {
        $jsonValues[$property.Name] = if ($property.Value -is [bool]) {
            if ($property.Value) { 'y' } else { '<unset>' }
        } elseif ($property.Value -is [string]) { '"' + $property.Value + '"' } else { [string]$property.Value }
    }
    Assert-PreserveConfig $jsonValues $CotaImageCounter
    foreach ($values in @((Get-PreserveConfig $config), $jsonValues)) {
        Assert-FeInstallConfig $values
        if (($values['COMPANION_COTA_STORAGE_WITNESS'] -eq 'y') -ne $CotaStorageWitness.IsPresent -or
            ($values['COMPANION_COTA_STORAGE_SNAPSHOT'] -eq 'y') -ne $CotaStorageSnapshot.IsPresent) {
            throw 'Input/JSON maintenance selection differs from the generated header.'
        }
        if ($CotaStorageSnapshot -and $values['COMPANION_COTA_SNAPSHOT_RECIPIENT'] -ne ('"' + $CotaSnapshotRecipient + '"')) {
            throw 'Input/JSON encrypted snapshot recipient differs from the exact public recipient.'
        }
    }
    $bootValues = Get-PreserveConfig $bootHeader -Header
    Assert-PreserveStartupConfig $bootValues
    if ($bootValues['SECURE_FLASH_ENC_ENABLED'] -eq 'y' -or $bootValues['EFUSE_VIRTUAL'] -eq 'y') {
        throw 'Preservation bootloader must retain pre-commissioning encryption settings.'
    }
    $cacheText = [IO.File]::ReadAllText($cache).Replace('\', '/')
    $absoluteConfig = [IO.Path]::GetFullPath($config).Replace('\', '/')
    $sdkBinding = [regex]::Matches($cacheText, '(?m)^SDKCONFIG:[A-Z]+=([^\r\n]+)\r?$')
    if ($sdkBinding.Count -ne 1 -or $sdkBinding[0].Groups[1].Value -ne $absoluteConfig) {
        throw 'Actual CMake SDKCONFIG differs from the isolated preservation input.'
    }
    $compile = @(Get-Content -Raw -LiteralPath $commands | ConvertFrom-Json)
    $preserveCommand = @($compile | Where-Object { (Split-Path -Leaf $_.file) -eq 'cota_nvs_preserve.c' })
    $configInclude = '-I' + ([IO.Path]::GetDirectoryName($header)).Replace('\', '/')
    if ($preserveCommand.Count -ne 1 -or -not $preserveCommand[0].command.Replace('\', '/').Contains($configInclude) -or
        -not [IO.File]::ReadAllText($implementation).Contains('#include "sdkconfig.h"')) {
        throw 'Actual preservation translation unit/config header binding missing.'
    }
    $startupCommand = @($compile | Where-Object { (Split-Path -Leaf $_.file) -eq 'esp_efuse_startup.c' })
    if ($startupCommand.Count -ne 1 -or -not $startupCommand[0].command.Replace('\', '/').Contains($configInclude)) {
        throw 'Actual SDK eFuse startup/config header binding missing.'
    }
    $nmBinding = [regex]::Matches($cacheText, '(?m)^CMAKE_NM:FILEPATH=([^\r\n]+)\r?$')
    if ($nmBinding.Count -ne 1 -or -not (Test-Path -LiteralPath $nmBinding[0].Groups[1].Value -PathType Leaf)) {
        throw 'Actual SDK toolchain symbol inspector missing.'
    }
    $targetNm = $nmBinding[0].Groups[1].Value
    $feObject = Join-Path $build 'target\cota_fe_install.c.o'
    $feSource = Join-Path $project 'target\cota_fe_install.c'
    $feCommand = @($compile | Where-Object { (Split-Path -Leaf $_.file) -eq 'cota_fe_install.c' })
    if ($feCommand.Count -ne 1 -or -not $feCommand[0].command.Replace('\', '/').Contains($configInclude) -or
        -not [IO.File]::ReadAllText($feSource).Contains('#include "sdkconfig.h"')) {
        throw 'Actual FE key installation translation unit/config binding missing.'
    }
    $feDependencies = @(& $targetNm --undefined-only $feObject 2>&1)
    if ($LASTEXITCODE -ne 0) { throw 'Cannot inspect actual FE installer object.' }
    $feSymbols = @($feDependencies | ForEach-Object { ([string]$_).Trim().Split(' ')[-1] })
    if ($CotaFeKeyInstall) {
        $writers = @($feSymbols | Where-Object {
            $_ -notin @('esp_efuse_get_key_dis_write', 'esp_efuse_get_keypurpose_dis_write') -and
            $_ -match '(esp_efuse_.*(write|burn|enable|disable|set|batch)|esp_flash_(write|erase|set)|esp_partition_(write|erase)|nvs_(set|commit|erase|open|flash_init)|esp_ota_(begin|end|write|abort|mark)|printf|log_write)'
        })
        if ($writers.Count -ne 1 -or $writers[0] -ne 'esp_efuse_write_key') {
            throw 'Installer must retain exactly the official key-write API and no other mutation/plaintext log dependency.'
        }
        $feGcm = 'mbedtls_gcm_auth_decrypt'
        if ('esp_aes_gcm_auth_decrypt' -in $feSymbols) {
            $gcmAlias = [IO.Path]::GetFullPath((Join-Path (Split-Path -Parent $startupCommand[0].file) '../../mbedtls/port/include/gcm_alt.h'))
            if ($witnessValues['MBEDTLS_HARDWARE_AES'] -ne 'y' -or
                -not [IO.File]::ReadAllText($gcmAlias).Contains('#define mbedtls_gcm_auth_decrypt    esp_aes_gcm_auth_decrypt')) {
                throw 'Actual installer hardware AES-GCM differs from the configured SDK alias.'
            }
            $feGcm = 'esp_aes_gcm_auth_decrypt'
            $paths += $gcmAlias
        }
        foreach ($symbol in @('mbedtls_ecdh_make_public', 'mbedtls_ecdh_calc_secret', 'mbedtls_hkdf', $feGcm,
            'bootloader_random_enable', 'bootloader_random_disable', 'esp_efuse_write_key')) {
            if ($symbol -notin $feSymbols) { throw "Installer dependency missing: $symbol" }
        }
    } elseif (@($feDependencies | Where-Object { ([string]$_).Trim() }).Count -ne 0) {
        throw 'Disabled normal FE installer retains SDK dependencies.'
    }
    $paths += @($feObject, $feSource, (Join-Path $project 'target\cota_fe_install.h'))
    if ($CotaStorageWitness) {
        $witnessObject = Join-Path $build 'target\cota_storage_witness.c.o'
        $keyObject = Join-Path $build 'target\cota_nvs_preserve.c.o'
        $witnessCommand = @($compile | Where-Object { (Split-Path -Leaf $_.file) -eq 'cota_storage_witness.c' })
        if ($witnessCommand.Count -ne 1 -or -not $witnessCommand[0].command.Replace('\', '/').Contains($configInclude)) {
            throw 'Actual storage witness/config binding missing.'
        }
        foreach ($object in @($keyObject, $witnessObject)) {
            $dependencies = @(& $targetNm --undefined-only $object 2>&1)
            if ($LASTEXITCODE -ne 0 -or ($dependencies -join "`n") -match '(esp_efuse_.*(write|burn|enable|disable|set|batch)|esp_flash_(write|erase|set)|esp_partition_(write|erase)|nvs_(set|commit|erase|open|flash_init)|esp_ota_(begin|end|write|abort|mark))') {
                throw 'Read-only witness/key object retains a mutation dependency.'
            }
        }
        $paths += @($keyObject, $witnessObject, (Join-Path $project 'target\cota_storage_witness.c'))
    }
    if ($CotaStorageSnapshot) {
        $snapshotObject = Join-Path $build 'target\cota_storage_snapshot.c.o'
        $snapshotSource = Join-Path $project 'target\cota_storage_snapshot.c'
        $snapshotCommand = @($compile | Where-Object { (Split-Path -Leaf $_.file) -eq 'cota_storage_snapshot.c' })
        if ($snapshotCommand.Count -ne 1 -or -not $snapshotCommand[0].command.Replace('\', '/').Contains($configInclude)) {
            throw 'Actual encrypted snapshot/config binding missing.'
        }
        $dependencies = @(& $targetNm --undefined-only $snapshotObject 2>&1)
        if ($LASTEXITCODE -ne 0 -or ($dependencies -join "`n") -match
            '(esp_efuse_.*(write|burn|enable|disable|set|batch)|esp_flash_(write|erase|set)|esp_partition_(write|erase)|nvs_(set|commit|erase|open|flash_init)|esp_ota_(begin|end|write|abort|mark)|printf|log_write)') {
            throw 'Encrypted snapshot retains a mutation/plaintext log dependency.'
        }
        $gcmSymbol = 'mbedtls_gcm_crypt_and_tag'
        if (($dependencies -join "`n") -match '\besp_aes_gcm_crypt_and_tag\b') {
            $gcmAlias = [IO.Path]::GetFullPath((Join-Path (Split-Path -Parent $startupCommand[0].file) '../../mbedtls/port/include/gcm_alt.h'))
            if ($witnessValues['MBEDTLS_HARDWARE_AES'] -ne 'y' -or
                -not [IO.File]::ReadAllText($gcmAlias).Contains('#define mbedtls_gcm_crypt_and_tag   esp_aes_gcm_crypt_and_tag')) {
                throw 'Actual hardware AES-GCM must match the configured SDK alias.'
            }
            $gcmSymbol = 'esp_aes_gcm_crypt_and_tag'
            $paths += $gcmAlias
        }
        foreach ($symbol in @('mbedtls_ecdh_make_public', 'mbedtls_ecdh_calc_secret', 'mbedtls_hkdf', $gcmSymbol, 'bootloader_random_enable', 'bootloader_random_disable')) {
            if (($dependencies -join "`n") -notmatch ('\b' + $symbol + '\b')) { throw "Snapshot dependency missing: $symbol" }
        }
        $paths += @($snapshotObject, $snapshotSource, (Join-Path $project 'target\cota_storage_snapshot.h'))
    }
    $startupUndefined = @(& $targetNm --undefined-only $startupObject 2>&1)
    if ($LASTEXITCODE -ne 0 -or ($startupUndefined -join "`n") -match
        '(esp_efuse_.*(write|burn|enable|disable|set|batch)|esp_secure_boot_init_checks|esp_flash_encryption_init_checks)') {
        throw 'Actual SDK startup object contains a security initialization or eFuse writer dependency.'
    }
    $elfDefined = @(& $targetNm --defined-only $elf 2>&1)
    $elfSymbols = $elfDefined -join "`n"
    if ($LASTEXITCODE -ne 0 -or $elfSymbols -notmatch '(?m)\b__esp_system_init_fn_init_efuse\r?$' -or
        $elfSymbols -match '(?m)\b(esp_efuse_enable_rom_secure_download_mode|esp_efuse_disable_rom_download_mode|esp_efuse_set_rom_log_scheme|esp_secure_boot_init_checks|esp_flash_encryption_init_checks)\r?$') {
        throw 'Actual maintenance ELF lacks the checked startup initializer or retains an automatic security writer.'
    }
    $mapText = [IO.File]::ReadAllText($map)
    if ($mapText -notmatch 'libefuse\.a\(esp_efuse_startup\.c\.o\)') {
        throw 'Actual maintenance ELF map is not bound to the checked SDK startup object.'
    }
    $startupSource = [IO.Path]::GetFullPath($startupCommand[0].file)
    $paths += @($startupSource, $targetNm)
    $mainText = [IO.File]::ReadAllText($main)
    if ($mainText -notmatch '(?s)void app_main\(void\)\s*\{\s*#if defined\(CONFIG_COMPANION_COTA_NVS_PRESERVE\).*?companion_cota_nvs_preserve_run\(\);.*?for\s*\(;;\)\s*\{\s*vTaskDelay\(pdMS_TO_TICKS\(1000U\)\);\s*\}\s*#endif') {
        throw 'Preservation must execute at app_main entry and park before product services.'
    }
    $bytes = [IO.File]::ReadAllBytes($bin)
    if ($bytes.Length -lt 256 -or $bytes.Length -gt 0x500000 -or $bytes[0] -ne 0xe9 -or
        [BitConverter]::ToUInt32($bytes, 32) -ne 0xabcd5432L -or [BitConverter]::ToUInt32($bytes, 36) -ne $CotaImageCounter) {
        throw 'Actual preservation binary descriptor/capacity mismatch.'
    }
    $version = [Text.Encoding]::ASCII.GetString($bytes, 48, 32).Split([char]0)[0]
    if ($version -ne $ExpectedSourceCommit.Substring(0, 7) -or $version.Contains('-dirty') -or
        -not [Text.Encoding]::ASCII.GetString($bytes).Contains('COTA NVS preservation result=')) {
        throw 'Actual maintenance image identity/status branch missing.'
    }
    $head = (& git -C $project rev-parse HEAD | Out-String).Trim()
    if ($CotaFeKeyInstall) {
        foreach ($publicText in @($CotaFeInstallRecipient, $CotaFeInstallBinding, 'COTAFE H ', 'COTA FE result=', 'COTAFEK1')) {
            if (-not [Text.Encoding]::ASCII.GetString($bytes).Contains($publicText)) {
                throw 'Actual installer public recipient/binding/protocol/status missing from the bound image.'
            }
        }
    }
    if ($CotaStorageSnapshot -and (-not [Text.Encoding]::ASCII.GetString($bytes).Contains($CotaSnapshotRecipient) -or
        -not [Text.Encoding]::ASCII.GetString($bytes).Contains('COTASNAP H ') -or
        -not [Text.Encoding]::ASCII.GetString($bytes).Contains('COTA SNAPSHOT result='))) {
        throw 'Actual snapshot public recipient/USB transport/status missing from the bound image.'
    }
    if ($LASTEXITCODE -ne 0 -or $head -ne $ExpectedSourceCommit) { throw 'Preservation source no longer matches its recorded clean archive.' }
    $report = [ordered]@{
        status = 'PASS'; sourceCommit = $head; imageCounter = $CotaImageCounter; appVersion = $version
        firmwareBytes = $bytes.Length; sdkconfigBinding = $absoluteConfig
        encryptedSnapshot = $CotaStorageSnapshot.IsPresent; publicSnapshotRecipient = $CotaSnapshotRecipient
        feKeyInstallation = $CotaFeKeyInstall.IsPresent; publicFeInstallRecipient = $CotaFeInstallRecipient
        feInstallBinding = $CotaFeInstallBinding
        feInstaller = [ordered]@{ object = $feObject; undefinedSymbols = $feSymbols
            mutationBoundary = if ($CotaFeKeyInstall) { 'one official esp_efuse_write_key in authenticated explicit install; validate does not call it' } else { 'disabled object, zero SDK dependencies' }
            acceptance = 'desktop only; no installed key or physical protection claim' }
        maintenanceBranch = 'app_main entry, one preservation call, park before product/NVS services'
        security = 'pre-native SB/FE and automatic security/ROM-log eFuse startup writers disabled; existing HMAC KEY0, no first-provision or private build signing'
        sdkStartup = [ordered]@{ source = $startupSource; object = $startupObject; configHeader = $header
            undefinedSymbols = @($startupUndefined | ForEach-Object { ([string]$_).Trim() }); automaticEfuseWriterDependencies = 'none'
            initializerLinked = $true; forbiddenAutomaticSecuritySymbolsInElf = 'none'; elfMapBinding = 'libefuse.a(esp_efuse_startup.c.o)' }
        files = @($paths | ForEach-Object { [pscustomobject]@{ path = $_; bytes = (Get-Item -LiteralPath $_).Length; sha256 = (Get-FileHash -LiteralPath $_ -Algorithm SHA256).Hash.ToLowerInvariant() } })
        hardwareEffects = 'none'; limitations = @('Desktop build only; actual compatible key installation and live NVS integrity remain separate HIL predicates.')
    }
    if (-not [string]::IsNullOrWhiteSpace($ReportPath)) {
        [IO.File]::WriteAllText([IO.Path]::GetFullPath($ReportPath), ($report | ConvertTo-Json -Depth 6) + "`n", [Text.UTF8Encoding]::new($false))
    }
    Write-Output "PASS preservation actual build: commit=$head counter=$CotaImageCounter bytes=$($bytes.Length); no hardware operation."
    return
}

$workspace = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$board = Join-Path $workspace 's3'
if ([string]::IsNullOrWhiteSpace($LogPath)) { $LogPath = Join-Path $workspace 'artifacts\s3\cota-nvs-preserve-20261005\focused.log' }
$output = Split-Path -Parent ([IO.Path]::GetFullPath($LogPath))
New-Item -ItemType Directory -Force -Path $output | Out-Null
$lines = [Collections.Generic.List[string]]::new()
function Checked([string]$Command, [string[]]$Arguments) {
    $result = @(& $Command @Arguments 2>&1)
    foreach ($line in $result) { $lines.Add([string]$line); Write-Output $line }
    if ($LASTEXITCODE -ne 0) { throw "Command failed: $Command exit=$LASTEXITCODE" }
}
function Rejected([scriptblock]$Action, [string]$Name) {
    $rejected = $false
    try { & $Action | Out-Null } catch { $rejected = $true }
    if (-not $rejected) { throw "Unsafe preservation profile accepted: $Name" }
}
$configSource = Join-Path $board 'sdkconfig.telesky-esp32-s3'
$overlay = Join-Path $board 'sdkconfig.cota-release.defaults'
$inputs = @($configSource, $overlay)
$hashes = @($inputs | ForEach-Object { (Get-FileHash -LiteralPath $_ -Algorithm SHA256).Hash })
$configOutput = Join-Path $board ('.pio\config\sdkconfig.cota-release-contract-' + [Guid]::NewGuid().ToString('N'))
try {
    $compiler = (Get-Command clang -ErrorAction Stop).Source
    $nm = (Get-Command llvm-nm -ErrorAction Stop).Source
    $common = @('-std=c11', '-Wall', '-Wextra', '-Wpedantic', '-Werror',
        '-I', (Join-Path $board 'target'), '-I', (Join-Path $board 'tests\host\stubs\cota_nvs_preserve'))
    $exe = Join-Path $output 'test_s3_cota_nvs_preserve.exe'
    Checked $compiler ($common + @((Join-Path $board 'tests\host\test_s3_cota_nvs_preserve.c'), '-lbcrypt', '-o', $exe))
    Checked $exe @()
    $source = Join-Path $board 'target\cota_nvs_preserve.c'
    $object = Join-Path $output 'nvs-preserve.o'
    Checked $compiler ($common + @('-c', $source, '-o', $object))
    $undefined = @(& $nm --undefined-only $object 2>&1)
    if ($LASTEXITCODE -ne 0 -or ($undefined -join "`n") -match '(erase|generate|secure_init|nvs_open|efuse_write|efuse_burn|printf|log_write)') {
        throw 'Preservation object has forbidden storage/key-generation/eFuse/mount/log dependencies.'
    }
    $disabled = Join-Path $output 'nvs-preserve-disabled.o'
    Checked $compiler ($common + @('-Os', '-DCOTA_NVS_PRESERVE_DISABLED_TEST', '-c', $source, '-o', $disabled))
    $undefined = @(& $nm --undefined-only $disabled 2>&1)
    if ($LASTEXITCODE -ne 0 -or @($undefined | Where-Object { "$($_)".Trim() }).Count -gt 0) { throw 'Disabled object has SDK dependencies.' }
    $unsafeCompileFlags = @('CONFIG_NVS_ENCRYPTION=0', 'CONFIG_NVS_SEC_KEY_PROTECT_USING_HMAC=0',
        'CONFIG_NVS_SEC_HMAC_EFUSE_KEY_ID=1', 'CONFIG_SECURE_FLASH_ENC_ENABLED=1',
        'CONFIG_COMPANION_COTA_FIRST_PROVISION=1', 'CONFIG_EFUSE_VIRTUAL=1',
        'CONFIG_SECURE_BOOT=1', 'CONFIG_SECURE_BOOT_V2_ENABLED=1',
        'CONFIG_SECURE_SIGNED_ON_UPDATE_NO_SECURE_BOOT=1', 'CONFIG_SECURE_SIGNED_ON_BOOT_NO_SECURE_BOOT=1',
        'CONFIG_SECURE_ENABLE_SECURE_ROM_DL_MODE=1', 'CONFIG_SECURE_DISABLE_ROM_DL_MODE=1',
        'CONFIG_BOOTLOADER_APP_ANTI_ROLLBACK=1', 'CONFIG_BOOT_ROM_LOG_ALWAYS_OFF=1',
        'CONFIG_BOOT_ROM_LOG_ON_GPIO_HIGH=1', 'CONFIG_BOOT_ROM_LOG_ON_GPIO_LOW=1',
        'CONFIG_ESP32_DISABLE_BASIC_ROM_CONSOLE=1')
    foreach ($flag in $unsafeCompileFlags) {
        $compileFailure = @(& $compiler @common ("-D" + $flag) -c $source -o $object 2>&1)
        if ($LASTEXITCODE -eq 0 -or ($compileFailure -join "`n") -notmatch 'NVS preservation requires existing HMAC KEY0') {
            throw "Compile-time safety guard did not reject $flag"
        }
    }
    $lines.Add("PASS: no erase/key generation/eFuse/mount/log dependencies, optimized normal-mode zero dependencies, $($unsafeCompileFlags.Count) unsafe compile profiles rejected")
    $prepare = Join-Path $PSScriptRoot 'Prepare-CotaReleaseSdkconfig.ps1'
    & $prepare -SourceConfig $configSource -Overlay $overlay -Output $configOutput -CotaImageCounter 2 -CotaNvsPreserve | Out-Null
    $baseline = Get-PreserveConfig $configOutput
    Assert-PreserveConfig $baseline 2
    $preparedHash = (Get-FileHash -LiteralPath $configOutput -Algorithm SHA256).Hash
    & $prepare -SourceConfig $configSource -Overlay $overlay -Output $configOutput -CotaImageCounter 2 -CotaNvsPreserve | Out-Null
    if ((Get-FileHash -LiteralPath $configOutput -Algorithm SHA256).Hash -ne $preparedHash) { throw 'Preservation config is nondeterministic.' }
    foreach ($native in @($false, $true)) {
        & $prepare -SourceConfig $configSource -Overlay $overlay -Output $configOutput -CotaImageCounter 2 -CotaNativeSecurity:$native | Out-Null
        $normalConfig = Get-PreserveConfig $configOutput
        if ($normalConfig['COMPANION_COTA_NVS_PRESERVE'] -ne '<unset>' -or $normalConfig['SECURE_BOOT'] -ne 'y' -or
            ($native -and ($normalConfig['SECURE_ENABLE_SECURE_ROM_DL_MODE'] -ne 'y' -or
                $normalConfig['SECURE_FLASH_ENC_ENABLED'] -ne 'y'))) {
            throw 'Maintenance settings leaked into normal/native release security policy.'
        }
    }
    $unsafeConfigNames = @('COMPANION_COTA_NVS_PRESERVE', 'NVS_ENCRYPTION', 'NVS_SEC_KEY_PROTECT_USING_HMAC',
        'COMPANION_COTA_FIRST_PROVISION', 'SECURE_FLASH_ENC_ENABLED', 'FLASH_ENCRYPTION_ENABLED',
        'NVS_SEC_KEY_PROTECT_USING_FLASH_ENC', 'EFUSE_VIRTUAL', 'SECURE_BOOT_BUILD_SIGNED_BINARIES',
        'NVS_SEC_HMAC_EFUSE_KEY_ID', 'COMPANION_COTA_IMAGE_COUNTER', 'SECURE_BOOT_SIGNING_KEY',
        'BOOT_ROM_LOG_ALWAYS_ON') + $preserveStartupDisabled
    foreach ($name in $unsafeConfigNames) {
        $bad = $baseline.Clone()
        $bad[$name] = if ($name -in @('COMPANION_COTA_NVS_PRESERVE', 'NVS_ENCRYPTION', 'NVS_SEC_KEY_PROTECT_USING_HMAC', 'BOOT_ROM_LOG_ALWAYS_ON')) { '<unset>' }
            elseif ($name -eq 'NVS_SEC_HMAC_EFUSE_KEY_ID') { '1' } elseif ($name -eq 'COMPANION_COTA_IMAGE_COUNTER') { '3' }
            elseif ($name -eq 'SECURE_BOOT_SIGNING_KEY') { '"fixture.pem"' } else { 'y' }
        Rejected { Assert-PreserveConfig $bad 2 } $name
    }
    foreach ($flag in @('CotaFirstProvision', 'CotaNativeSecurity')) {
        $selection = @{ $flag = $true }
        Rejected { & $prepare -SourceConfig $configSource -Overlay $overlay -Output $configOutput -CotaNvsPreserve @selection } $flag
    }
    $builder = Join-Path $PSScriptRoot 'Invoke-Build.ps1'
    Rejected { & $builder -CotaNvsPreserve } 'development build'
    foreach ($flag in @('CotaFirstProvision', 'CotaNativeSecurity', 'CotaNativeBootloaderOnly')) {
        $selection = @{ $flag = $true }
        Rejected { & $builder -Environment telesky-esp32-s3-v1-release -CotaNvsPreserve @selection } $flag
    }
    foreach ($script in @($PSCommandPath, $builder, $prepare, (Join-Path $PSScriptRoot 'Invoke-HostTests.ps1'))) {
        $tokens = $null; $errors = $null
        $null = [Management.Automation.Language.Parser]::ParseFile($script, [ref]$tokens, [ref]$errors)
        if ($errors.Count -gt 0) { throw "PowerShell parse errors: $script" }
    }
    for ($i = 0; $i -lt $inputs.Count; ++$i) {
        if ((Get-FileHash -LiteralPath $inputs[$i] -Algorithm SHA256).Hash -ne $hashes[$i]) { throw 'Original board config/overlay changed.' }
    }
    $lines.Add("PASS: opt-in/default/native security isolation, deterministic config, $($unsafeConfigNames.Count) unsafe inspector mutations, public option exclusions, original inputs and PS AST")
    $lines.Add('PASS: desktop SDK-model fault/restart checks; physical key installation and encrypted NVS preservation remain unverified')
} catch {
    $lines.Add("FAIL: $($_.Exception.Message)")
    throw
} finally {
    if (Test-Path -LiteralPath $configOutput) { Remove-Item -LiteralPath $configOutput }
    $lines | Set-Content -Encoding utf8 -LiteralPath $LogPath
}
# Negative compiler tests intentionally set a nonzero native exit code. Publish
# success only after all expected rejection checks and input cleanup completed.
$global:LASTEXITCODE = 0
