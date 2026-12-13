[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string]$ProjectRoot,
    [Parameter(Mandatory = $true)][string]$BuildRoot,
    [Parameter(Mandatory = $true)][ValidatePattern('^[0-9a-f]{40}$')][string]$ExpectedSourceCommit,
    [ValidateRange(1, 2147483647)][int]$CotaImageCounter = 1,
    [switch]$CotaFirstProvision,
    [switch]$UsbBoardOnly,
    [string]$PairCommissionPublicConfig = '',
    [switch]$BootloaderOnly,
    [string]$ReportPath
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'Read-CotaPairPublicConfig.ps1')
$pairPublic = Read-CotaPairPublicConfig $PairCommissionPublicConfig
if ($null -ne $pairPublic -and ($BootloaderOnly -or $CotaFirstProvision -or -not $UsbBoardOnly)) {
    throw 'Pair maintenance requires an exclusive full native USB build.'
}

function Assert-NativeSecurityConfig([hashtable]$Values, [int]$Counter, [bool]$FirstProvision, [bool]$UsbScope, [switch]$Bootloader, $PairPublic = $null) {
    $enabled = @(
        'SECURE_BOOT', 'SECURE_BOOT_V2_ENABLED', 'SECURE_BOOT_V2_RSA_ENABLED',
        'SECURE_SIGNED_APPS_RSA_SCHEME', 'SECURE_FLASH_ENC_ENABLED',
        'SECURE_FLASH_ENCRYPTION_AES128', 'SECURE_FLASH_ENCRYPTION_MODE_RELEASE',
        'SECURE_FLASH_CHECK_ENC_EN_IN_APP', 'NVS_ENCRYPTION',
        'NVS_SEC_KEY_PROTECT_USING_FLASH_ENC', 'SECURE_ENABLE_SECURE_ROM_DL_MODE',
        'ESPTOOLPY_NO_STUB', 'BOOTLOADER_APP_ROLLBACK_ENABLE',
        'USJ_ENABLE_USB_SERIAL_JTAG', 'ESP_CONSOLE_SECONDARY_USB_SERIAL_JTAG',
        'BOOTLOADER_COMPILER_OPTIMIZATION_SIZE', 'BOOTLOADER_LOG_LEVEL_ERROR',
        'BOOTLOADER_WDT_ENABLE', 'BOOTLOADER_REGION_PROTECTION_ENABLE',
        'LOG_VERSION_2', 'BOOTLOADER_LOG_VERSION_2', 'LOG_MODE_TEXT',
        'LOG_MODE_TEXT_EN', 'BOOTLOADER_LOG_MODE_BINARY', 'BOOTLOADER_LOG_MODE_BINARY_EN',
        'COMPILER_OPTIMIZATION_ASSERTIONS_ENABLE', 'COMPILER_HIDE_PATHS_MACROS'
    )
    if ($Bootloader) {
        # The IDF bootloader has its own smaller Kconfig graph; NVS, USB driver
        # and application COTA options are checked in the application outputs.
        $enabled = @($enabled | Where-Object { $_ -notin @('NVS_ENCRYPTION', 'NVS_SEC_KEY_PROTECT_USING_FLASH_ENC', 'USJ_ENABLE_USB_SERIAL_JTAG') })
    }
    $disabled = @(
        'SECURE_BOOT_BUILD_SIGNED_BINARIES', 'SECURE_BOOT_INSECURE', 'SECURE_BOOT_ALLOW_JTAG',
        'SECURE_BOOT_ALLOW_UNUSED_DIGEST_SLOTS', 'SECURE_BOOT_ALLOW_SHORT_APP_PARTITION',
        'SECURE_BOOT_V2_ALLOW_EFUSE_RD_DIS', 'SECURE_BOOT_SKIP_WRITE_PROTECTION_SCA',
        'SECURE_FLASH_ENCRYPTION_AES256', 'SECURE_FLASH_ENCRYPTION_MODE_DEVELOPMENT',
        'SECURE_FLASH_UART_BOOTLOADER_ALLOW_ENC', 'SECURE_FLASH_UART_BOOTLOADER_ALLOW_DEC',
        'SECURE_FLASH_UART_BOOTLOADER_ALLOW_CACHE', 'SECURE_FLASH_SKIP_WRITE_PROTECTION_CACHE',
        'SECURE_DISABLE_ROM_DL_MODE', 'SECURE_INSECURE_ALLOW_DL_MODE',
        'NVS_SEC_KEY_PROTECT_USING_HMAC', 'EFUSE_VIRTUAL', 'BOOTLOADER_APP_ANTI_ROLLBACK',
        'LOG_VERSION_1', 'BOOTLOADER_LOG_VERSION_1', 'BOOTLOADER_LOG_MODE_TEXT',
        'BOOTLOADER_LOG_MODE_TEXT_EN', 'LOG_MODE_BINARY', 'LOG_MODE_BINARY_EN',
        'COMPILER_OPTIMIZATION_ASSERTIONS_DISABLE', 'COMPILER_OPTIMIZATION_ASSERTIONS_SILENT',
        'COMPILER_OPTIMIZATION_CHECKS_SILENT'
    )
    if ($null -ne $PairPublic) {
        if ($FirstProvision -or -not $UsbScope) { throw 'Pair maintenance scope mismatch.' }
        $enabled = @($enabled | Where-Object { $_ -ne 'ESP_CONSOLE_SECONDARY_USB_SERIAL_JTAG' }) +
            @('ESP_CONSOLE_UART_DEFAULT','ESP_CONSOLE_UART','ESP_CONSOLE_SECONDARY_NONE')
        $disabled += @('ESP_CONSOLE_USB_CDC','ESP_CONSOLE_USB_SERIAL_JTAG',
            'ESP_CONSOLE_SECONDARY_USB_SERIAL_JTAG','ESP_CONSOLE_USB_SERIAL_JTAG_ENABLED')
    }
    foreach ($name in $enabled) {
        if ($Values[$name] -ne 'y') { throw "Native SDK must enable CONFIG_$name." }
    }
    foreach ($name in $disabled) {
        if ($Values.ContainsKey($name) -and $Values[$name] -notin @('<unset>', 'n')) {
            throw "Native SDK must disable CONFIG_$name."
        }
    }
    if ($Values['BOOTLOADER_LOG_LEVEL'] -ne '1') { throw 'Native bootloader must retain error diagnostics with size optimization.' }
    if ($Values['COMPILER_OPTIMIZATION_ASSERTION_LEVEL'] -ne '2') { throw 'Native assertions must retain verbose failure diagnostics.' }
    if (-not $Bootloader) {
        $pairSettings = Get-CotaPairPublicSettings $PairPublic
        foreach ($name in $pairSettings.Keys) {
            $actual = $Values[$name]
            if ($null -eq $PairPublic -and ($null -eq $actual -or $actual -in @('<unset>','n'))) { continue }
            if ($name -eq 'COMPANION_COTA_PAIR_GENERATION') {
                $number = if ($actual -match '^0x[0-9a-fA-F]+$') { [Convert]::ToUInt32($actual.Substring(2),16) } else { [uint32]::Parse($actual) }
                $expected = if ($null -ne $PairPublic) { [uint32]$PairPublic.generation } else { 0 }
                if ($number -ne $expected) { throw 'Native SDK pair generation mismatch.' }
            } elseif ($actual -cne $pairSettings[$name]) { throw "Native SDK pair public setting mismatch: $name" }
        }
        if ($null -ne $PairPublic) {
            if ($Values['SECURE_SIGNED_ON_UPDATE'] -ne 'y') { throw 'Pair maintenance requires signed update validation.' }
            foreach ($name in @('COMPANION_COTA_NVS_PRESERVE','COMPANION_COTA_STORAGE_WITNESS',
                'COMPANION_COTA_STORAGE_SNAPSHOT','COMPANION_COTA_FE_KEY_INSTALL')) {
                if ($Values[$name] -eq 'y') { throw 'Conflicting pair maintenance mode.' }
            }
        }
        if ($Values['COMPANION_COTA_IMAGE_COUNTER'] -ne [string]$Counter) { throw 'Native SDK image counter mismatch.' }
        $maintenance = $Values.ContainsKey('COMPANION_COTA_FIRST_PROVISION') -and $Values['COMPANION_COTA_FIRST_PROVISION'] -eq 'y'
        if ($maintenance -ne $FirstProvision) { throw 'Native SDK maintenance selection mismatch.' }
        $usb = $Values.ContainsKey('COMPANION_COTA_USB_BOARD_ONLY') -and $Values['COMPANION_COTA_USB_BOARD_ONLY'] -eq 'y'
        if ($usb -ne $UsbScope) { throw 'Native SDK USB qualification selection mismatch.' }
        if ($Values['SPIRAM_USE_MALLOC'] -ne 'y' -or
            $Values['SPIRAM_MALLOC_RESERVE_INTERNAL'] -ne '32768') {
            throw 'Native SDK must retain PSRAM malloc and the 32KiB internal/DMA reserve.'
        }
    }
    if ($Values.ContainsKey('SECURE_BOOT_SIGNING_KEY') -and $Values['SECURE_BOOT_SIGNING_KEY'] -notin @('<unset>', '""')) {
        throw 'Native SDK contains a private signing key reference.'
    }
}

function Get-SignedV2Length([long]$UnsignedLength) {
    # espsecure.sign_secure_boot_v2: pad content to 4096, append one signature sector.
    if ($UnsignedLength -le 0) { throw 'Secure Boot v2 input must be nonempty.' }
    return [long]([Math]::Ceiling($UnsignedLength / 4096.0) * 4096 + 4096)
}

function Get-NativeCompileEvidence([object[]]$Commands, [string]$EmptyShimPath, [switch]$Bootloader) {
    $code = @($Commands | Where-Object { $_.file -match '\.(c|cpp|cxx)$' })
    $checked = 0
    $emptyShims = 0
    foreach ($command in $code) {
        if ($Bootloader -and [string]::Equals([string]$command.file, $EmptyShimPath, [StringComparison]::OrdinalIgnoreCase)) {
            # IDF adds an empty touch-only C file to satisfy add_executable.
            # PlatformIO links component libraries and never compiles this file.
            if ((Split-Path -Leaf $EmptyShimPath) -ne 'project_elf_src_esp32s3.c' -or
                ((Test-Path -LiteralPath $EmptyShimPath) -and (Get-Item -LiteralPath $EmptyShimPath).Length -ne 0)) {
                throw 'The SDK executable placeholder must contain no code.'
            }
            $emptyShims++
            continue
        }
        $hasLto = [string]$command.command -match '(^|\s)-flto(?:\s|$)'
        $hasFatLto = [string]$command.command -match '(^|\s)-ffat-lto-objects(?:\s|$)'
        $disablesLto = [string]$command.command -match '(^|\s)-fno-lto(?:\s|$)'
        if (($Bootloader -and (-not $hasLto -or -not $hasFatLto -or $disablesLto)) -or
            (-not $Bootloader -and ($hasLto -or $hasFatLto))) {
            throw 'Native LTO must apply only to all actual bootloader C/C++ compilation, preserving application optimization.'
        }
        $checked++
    }
    if ($checked -eq 0 -or $emptyShims -gt 1) { throw 'Native compile evidence must cover actual code and at most one SDK empty placeholder.' }
    return [pscustomobject]@{ scope = if ($Bootloader) { 'bootloader' } else { 'application' }; compiledCodeUnits = $checked; sdkEmptyExecutablePlaceholders = $emptyShims }
}

function Get-NativeLoaderEvidence([string]$SdkScriptPath, [string]$GeneratedScriptPath, [string]$MapPath, [string]$LinkOptions) {
    $sdkHash = (Get-FileHash -LiteralPath $SdkScriptPath -Algorithm SHA256).Hash.ToLowerInvariant()
    if ($sdkHash -ne '45cda21b3c7744049559446d2360209ce1d935cd3fa66b5374453e05cd62b576') {
        throw 'Unreviewed native bootloader linker source.'
    }
    $sdkText = [IO.File]::ReadAllText($SdkScriptPath)
    $anchor = '    _loader_text_start = ABSOLUTE(.);'
    $expected = $sdkText.Replace($anchor, $anchor + "`n    *ltrans*.o(.literal .text .literal.* .text.*)")
    # Windows CMake file(WRITE) emits CRLF from the pinned LF SDK input.
    # Normalize only that representation; every other character stays exact.
    $generated = [IO.File]::ReadAllText($GeneratedScriptPath).Replace("`r`n", "`n")
    if ($expected -eq $sdkText -or $generated -cne $expected -or
        $LinkOptions -notmatch '(^|\s)-T\s+cota_native_lto\.ld(?:\s|$)' -or
        $LinkOptions -match '(^|\s)-T\s+bootloader\.ld(?:\s|$)') {
        throw 'Native linker must use only the exact reviewed snapshot LTO selector without changing SDK memory regions.'
    }
    $mapText = [IO.File]::ReadAllText($MapPath)
    $symbols = @{}
    foreach ($name in @('_loader_text_start', '_loader_text_end', '_dram_start', 'call_start_cpu0')) {
        $matches = [regex]::Matches($mapText, '(?m)^\s+0x([0-9a-fA-F]+)\s+' + [regex]::Escape($name) + '(?:\s|$)')
        if ($matches.Count -ne 1) { throw "Native loader map symbol missing or ambiguous: $name" }
        $symbols[$name] = [Convert]::ToInt64($matches[0].Groups[1].Value, 16)
    }
    if ($symbols['_loader_text_start'] -ne 0x403cb700 -or
        $symbols['_loader_text_end'] -le $symbols['_loader_text_start'] -or
        $symbols['_loader_text_end'] -gt 0x403d2700 -or $symbols['_dram_start'] -ne 0x3fce2700 -or
        $symbols['call_start_cpu0'] -lt $symbols['_loader_text_start'] -or
        $symbols['call_start_cpu0'] -ge $symbols['_loader_text_end']) {
        throw 'Native LTO code must fit the unchanged application-safe loader region and preserve data/stack boundaries.'
    }
    return [pscustomobject]@{ sdkLinkerSha256 = $sdkHash; linkerContentComparison = 'exact-single-selector-transform-with-CRLF-only-normalization'; loaderStart = $symbols['_loader_text_start']; loaderEnd = $symbols['_loader_text_end']; loaderCapacityBytes = 0x7000; loaderUsedBytes = $symbols['_loader_text_end'] - $symbols['_loader_text_start']; memoryRegions = 'unchanged-pinned-SDK'; startupInLoaderRegion = $true }
}

function Get-ConfigValues([string]$Path, [switch]$Header) {
    $values = @{}
    foreach ($line in [IO.File]::ReadAllLines($Path)) {
        if ($Header) {
            if ($line -match '^#define CONFIG_([A-Z0-9_]+) (.+)$') {
                $name = $Matches[1]; $value = $Matches[2]
                if ($values.ContainsKey($name)) { throw "Duplicate header setting: $name" }
                $values[$name] = if ($value -eq '1' -and $name -notin @('COMPANION_COTA_IMAGE_COUNTER', 'PARTITION_TABLE_OFFSET', 'BOOTLOADER_LOG_LEVEL', 'COMPILER_OPTIMIZATION_ASSERTION_LEVEL')) { 'y' } else { $value }
            }
        }
        elseif ($line -match '^CONFIG_([A-Z0-9_]+)=(.*)$') {
            $name = $Matches[1]; $value = $Matches[2]
            if ($values.ContainsKey($name)) { throw "Duplicate SDK setting: $name" }
            $values[$name] = $value
        }
        elseif ($line -match '^# CONFIG_([A-Z0-9_]+) is not set$') {
            $name = $Matches[1]
            if ($values.ContainsKey($name)) { throw "Duplicate SDK setting: $name" }
            $values[$name] = '<unset>'
        }
    }
    return $values
}

$project = [IO.Path]::GetFullPath($ProjectRoot)
$build = [IO.Path]::GetFullPath($BuildRoot)
$expectedBuild = [IO.Path]::GetFullPath((Join-Path $project '.pio\build\telesky-esp32-s3-v1-release'))
if (-not [string]::Equals($build, $expectedBuild, [StringComparison]::OrdinalIgnoreCase)) {
    throw 'Native build inspection requires the selected project release build directory.'
}
$configPath = Join-Path $project '.pio\config\sdkconfig.cota-release'
$headerPath = Join-Path $build 'config\sdkconfig.h'
$jsonPath = Join-Path $build 'config\sdkconfig.json'
$bootHeaderPath = Join-Path $build 'bootloader\config\sdkconfig.h'
$firmwarePath = Join-Path $build 'firmware.bin'
$bootloaderPath = Join-Path $build 'bootloader.bin'
$bootloaderElfPath = Join-Path $build 'bootloader.elf'
$elfPath = Join-Path $build 'firmware.elf'
$environmentPath = Join-Path $build 'config.env'
foreach ($path in @($configPath, $headerPath, $jsonPath, $bootHeaderPath, $bootloaderPath, $bootloaderElfPath, $environmentPath)) {
    if (-not (Test-Path -LiteralPath $path -PathType Leaf)) { throw "Native build output missing: $path" }
}
$configValues = Get-ConfigValues $configPath
$headerValues = Get-ConfigValues $headerPath -Header
Assert-NativeSecurityConfig $configValues $CotaImageCounter $CotaFirstProvision.IsPresent $UsbBoardOnly.IsPresent -PairPublic $pairPublic
Assert-NativeSecurityConfig $headerValues $CotaImageCounter $CotaFirstProvision.IsPresent $UsbBoardOnly.IsPresent -PairPublic $pairPublic
$jsonValues = @{}
$sdkJson = Get-Content -Raw -LiteralPath $jsonPath | ConvertFrom-Json
foreach ($property in $sdkJson.PSObject.Properties) {
    $jsonValues[$property.Name] = if ($property.Value -is [bool]) {
        if ($property.Value) { 'y' } else { '<unset>' }
    } elseif ($property.Value -is [string]) { '"' + $property.Value + '"' } else { [string]$property.Value }
}
Assert-NativeSecurityConfig $jsonValues $CotaImageCounter $CotaFirstProvision.IsPresent $UsbBoardOnly.IsPresent -PairPublic $pairPublic
$bootValues = Get-ConfigValues $bootHeaderPath -Header
Assert-NativeSecurityConfig $bootValues $CotaImageCounter $CotaFirstProvision.IsPresent $UsbBoardOnly.IsPresent -Bootloader -PairPublic $pairPublic
$environment = Get-Content -Raw -LiteralPath $environmentPath | ConvertFrom-Json
$sdkProjectCmakePath = Join-Path ([string]$environment.IDF_PATH) 'tools\cmake\project.cmake'
$sdkProjectCmake = [IO.File]::ReadAllText($sdkProjectCmakePath)
if (-not $sdkProjectCmake.Contains('set(project_elf_src ${CMAKE_BINARY_DIR}/project_elf_src_${IDF_TARGET}.c)') -or
    -not $sdkProjectCmake.Contains('COMMAND ${CMAKE_COMMAND} -E touch ${project_elf_src}') -or
    -not $sdkProjectCmake.Contains('add_executable(${project_elf} "${project_elf_src}")')) {
    throw 'Unrecognized SDK empty executable placeholder generation.'
}
$compileEvidence = @()
foreach ($commandsPath in @((Join-Path $build 'compile_commands.json'), (Join-Path $build 'bootloader\compile_commands.json'))) {
    if (-not (Test-Path -LiteralPath $commandsPath -PathType Leaf)) { throw "Native compile database missing: $commandsPath" }
    if ([IO.File]::ReadAllText($commandsPath) -match '(^|[\s"\\])-DNDEBUG(?:[=\s"\\]|$)') {
        throw 'Native compiler commands disable assertion execution with NDEBUG.'
    }
    $commands = Get-Content -Raw -LiteralPath $commandsPath | ConvertFrom-Json
    $bootloaderCommands = $commandsPath -eq (Join-Path $build 'bootloader\compile_commands.json')
    $compileEvidence += Get-NativeCompileEvidence -Commands $commands -Bootloader:$bootloaderCommands `
        -EmptyShimPath (Join-Path $build 'bootloader\project_elf_src_esp32s3.c')
}
$bootTargetPath = @(Get-ChildItem -LiteralPath (Join-Path $build 'bootloader\.cmake\api\v1\reply') -Filter 'target-bootloader.elf-*.json' | Select-Object -ExpandProperty FullName)
if ($bootTargetPath.Count -ne 1) { throw 'Expected exactly one actual CMake bootloader linker target.' }
$bootTarget = Get-Content -Raw -LiteralPath $bootTargetPath[0] | ConvertFrom-Json
$bootLinkOptions = $bootTarget.link.commandFragments.fragment -join ' '
if ($bootTarget.name -ne 'bootloader.elf' -or $bootTarget.type -ne 'EXECUTABLE' -or
    $bootLinkOptions -notmatch '(^|\s)-flto(?:\s|$)' -or $bootLinkOptions -match '(^|\s)-fno-lto(?:\s|$)') {
    throw 'Actual bootloader linker configuration must enable native LTO without a conflicting disable flag.'
}
$sdkLinkerPath = Join-Path ([string]$environment.IDF_PATH) 'components\bootloader\subproject\main\ld\esp32s3\bootloader.ld'
$nativeLinkerPath = Join-Path $project 'bootloader_components\cota_native_optimization\cota_native_lto.ld'
$bootMapPath = Join-Path $build 'bootloader\bootloader.map'
$loaderEvidence = Get-NativeLoaderEvidence -SdkScriptPath $sdkLinkerPath -GeneratedScriptPath $nativeLinkerPath -MapPath $bootMapPath -LinkOptions $bootLinkOptions
if ([Convert]::ToInt64($configValues['PARTITION_TABLE_OFFSET'], 16) -ne 0x8000 -or
    [Convert]::ToInt64($headerValues['PARTITION_TABLE_OFFSET'], 16) -ne 0x8000) {
    throw 'Native build changed the reviewed bootloader/partition table boundary.'
}
$espsecureSource = Join-Path (Split-Path -Parent ([string]$environment.IDF_PATH)) 'tool-esptoolpy\espsecure\__init__.py'
$espsecureText = [IO.File]::ReadAllText($espsecureSource)
if ($espsecureText -notmatch '(?m)^SECTOR_SIZE = 4096$' -or
    -not $espsecureText.Contains('f.write(contents + signature_sector)')) {
    throw 'Unrecognized pinned official Secure Boot v2 sizing implementation.'
}
$bootloaderLength = (Get-Item -LiteralPath $bootloaderPath).Length
$signedBootloaderLength = Get-SignedV2Length $bootloaderLength
if ($signedBootloaderLength -gt 0x8000) { throw "Signed native bootloader exceeds fixed 0x8000 boundary: $signedBootloaderLength bytes." }
$firmwareBytes = $null
$signedFirmwareLength = $null
if (-not $BootloaderOnly) {
    foreach ($path in @($firmwarePath, $elfPath)) {
        if (-not (Test-Path -LiteralPath $path -PathType Leaf)) { throw "Native application output missing: $path" }
    }
    $firmwareBytes = [IO.File]::ReadAllBytes($firmwarePath)
    if ($firmwareBytes.Length -lt 256 -or $firmwareBytes[0] -ne 0xE9 -or
        [BitConverter]::ToUInt32($firmwareBytes, 32) -ne 0xABCD5432L -or
        [BitConverter]::ToUInt32($firmwareBytes, 36) -ne $CotaImageCounter) {
        throw 'Native application descriptor does not contain the selected signed image counter.'
    }
    $actualVersion = [Text.Encoding]::UTF8.GetString($firmwareBytes, 48, 32).TrimEnd([char]0)
    $expectedVersion = "s3-cota-c$CotaImageCounter-g$($ExpectedSourceCommit.Substring(0,12))"
    if ($actualVersion -cne $expectedVersion) {
        throw "Native application version mismatch: expected=$expectedVersion actual=$actualVersion"
    }
    $signedFirmwareLength = Get-SignedV2Length $firmwareBytes.Length
    if ($signedFirmwareLength -gt 0x500000) { throw 'Signed native firmware exceeds the fixed OTA partition.' }
}
$head = (& git -C $project rev-parse HEAD | Out-String).Trim()
if ($LASTEXITCODE -ne 0 -or $head -ne $ExpectedSourceCommit) { throw 'Native build source commit does not match its recorded clean archive.' }
$recordPaths = @($configPath, $headerPath, $jsonPath, $bootHeaderPath, $bootloaderPath, $bootloaderElfPath, $espsecureSource, $sdkProjectCmakePath, $sdkLinkerPath, $nativeLinkerPath, $bootMapPath,
    (Join-Path $build 'compile_commands.json'), (Join-Path $build 'bootloader\compile_commands.json'), $bootTargetPath[0])
if (-not $BootloaderOnly) { $recordPaths += @($firmwarePath, $elfPath) }
$records = @($recordPaths | ForEach-Object {
    [pscustomobject]@{ path = $_; sha256 = (Get-FileHash -LiteralPath $_ -Algorithm SHA256).Hash.ToLowerInvariant(); bytes = (Get-Item -LiteralPath $_).Length }
})
$report = [ordered]@{
    status = 'PASS'; generatedAtUtc = [DateTime]::UtcNow.ToString('o'); sourceCommit = $head
    imageCounter = $CotaImageCounter; firstProvision = $CotaFirstProvision.IsPresent
    usbBoardOnly = $UsbBoardOnly.IsPresent
    pairCommissionMaintenance = $null -ne $pairPublic
    pairPublicConfigSha256 = if ($null -ne $pairPublic) { (Get-FileHash $PairCommissionPublicConfig -Algorithm SHA256).Hash.ToLowerInvariant() } else { $null }
    buildScope = if ($BootloaderOnly) { 'bootloader-capacity-only-not-application-verification' } else { 'full-native-build' }
    applicationDescriptorVerified = -not $BootloaderOnly.IsPresent
    security = 'SDK input, app header/JSON and bootloader header agree: SBv2/RSA, release FE AES128, Flash-backed NVS, secure ROM/no-stub; no private build signing/debug bypass/eFuse antirollback.'
    diagnostics = 'Bootloader ERROR logs use SDK V2 binary mode and require this exact ELF for decoding. Application logs remain text at existing severity with SDK V2 formatting; verbose assertions remain enabled. No NDEBUG or silent error-check macros.'
    optimization = 'Bootloader-only GCC LTO/fat objects verified in all actual C/C++ compiler commands and bootloader.elf linker target; opposing -fno-lto forbidden. SDK touch-only empty executable placeholder recorded separately; application optimization preserved.'
    compileEvidence = $compileEvidence
    loaderEvidence = $loaderEvidence
    unsignedBootloaderBytes = $bootloaderLength; signedBootloaderCapacityBytes = $signedBootloaderLength
    bootloaderAvailableBytes = 0x8000; signedBootloaderHeadroomBytes = 0x8000 - $signedBootloaderLength
    unsignedFirmwareBytes = if ($BootloaderOnly) { $null } else { $firmwareBytes.Length }; signedFirmwareCapacityBytes = $signedFirmwareLength
    files = $records; hardwareEffects = 'none'
    limitations = @('Unsigned desktop build; not installed security or HIL evidence.', 'Raw serial text alone cannot establish absence of binary bootloader errors; use the official decoder with the recorded ELF.', 'Live HMAC NVS preservation/migration, host FE key backup, secure USB recovery and stable first-boot power must be established before commissioning.')
}
if (-not [string]::IsNullOrWhiteSpace($ReportPath)) {
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent ([IO.Path]::GetFullPath($ReportPath))) | Out-Null
    [IO.File]::WriteAllText([IO.Path]::GetFullPath($ReportPath), ($report | ConvertTo-Json -Depth 6) + "`n", [Text.UTF8Encoding]::new($false))
}
Write-Output "PASS native SDK/build: source=$head counter=$CotaImageCounter maintenance=$($CotaFirstProvision.IsPresent); signed bootloader capacity=$signedBootloaderLength/32768; signed app capacity=$signedFirmwareLength/5242880."
