[CmdletBinding()]
param([string]$LogPath)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'Read-CotaPairPublicConfig.ps1')
$project = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$prepare = Join-Path $PSScriptRoot 'Prepare-CotaReleaseSdkconfig.ps1'
$source = Join-Path $project 'sdkconfig.telesky-esp32-s3'
$overlay = Join-Path $project 'sdkconfig.cota-release.defaults'
$output = Join-Path $project ('.pio\config\sdkconfig.cota-release-contract-' + [Guid]::NewGuid().ToString('N'))
$fixture = Join-Path $project ('.pio\cota-release-source-s3-cota-native-security-20261005-fixture-' + [Guid]::NewGuid().ToString('N'))
$inputHashes = @($source, $overlay | ForEach-Object { (Get-FileHash -LiteralPath $_ -Algorithm SHA256).Hash })
$lines = [Collections.Generic.List[string]]::new()
function Pass([string]$Message) { $lines.Add("PASS $Message"); Write-Output "PASS $Message" }
function Assert-Rejected([scriptblock]$Action, [string]$Name) {
    $rejected = $false
    try { & $Action | Out-Null } catch { $rejected = $true }
    if (-not $rejected) { throw "Unsafe native profile accepted: $Name" }
}
try {
    # Reuse actual inspector functions for adversarial checks; never execute a build.
    $tokens = $null; $errors = $null
    $ast = [Management.Automation.Language.Parser]::ParseFile((Join-Path $PSScriptRoot 'Test-CotaNativeSecurityBuild.ps1'), [ref]$tokens, [ref]$errors)
    if ($errors.Count -gt 0) { throw 'Native build inspector has PowerShell parse errors.' }
    foreach ($name in @('Assert-NativeSecurityConfig', 'Get-SignedV2Length', 'Get-ConfigValues', 'Get-NativeCompileEvidence', 'Get-NativeLoaderEvidence')) {
        $definition = @($ast.FindAll({ param($node) $node -is [Management.Automation.Language.FunctionDefinitionAst] -and $node.Name -eq $name }, $true))
        if ($definition.Count -ne 1) { throw "Native inspector function missing: $name" }
        . ([scriptblock]::Create($definition[0].Extent.Text))
    }
    & $prepare -SourceConfig $source -Overlay $overlay -Output $output -ProjectRoot $project | Out-Null
    $desktop = Get-ConfigValues $output
    if ($desktop['SECURE_FLASH_ENC_ENABLED'] -ne '<unset>' -or $desktop['FLASH_ENCRYPTION_ENABLED'] -ne '<unset>' -or
        $desktop['NVS_SEC_KEY_PROTECT_USING_HMAC'] -ne 'y' -or $desktop['COMPANION_COTA_FIRST_PROVISION'] -ne '<unset>') {
        throw 'Ordinary desktop release security/NVS defaults changed.'
    }
    Pass 'desktop release retains disabled Flash Encryption and existing HMAC NVS.'
    foreach ($maintenance in @($false, $true)) {
        & $prepare -SourceConfig $source -Overlay $overlay -Output $output -ProjectRoot $project `
            -CotaNativeSecurity -CotaFirstProvision:$maintenance -CotaImageCounter 2 | Out-Null
        $native = Get-ConfigValues $output
        Assert-NativeSecurityConfig $native 2 $maintenance
        if ($native['FLASH_ENCRYPTION_ENABLED'] -ne 'y') { throw 'Flash Encryption rename alias disagrees.' }
        $hash = (Get-FileHash -LiteralPath $output -Algorithm SHA256).Hash
        & $prepare -SourceConfig $source -Overlay $overlay -Output $output -ProjectRoot $project `
            -CotaNativeSecurity -CotaFirstProvision:$maintenance -CotaImageCounter 2 | Out-Null
        if ((Get-FileHash -LiteralPath $output -Algorithm SHA256).Hash -ne $hash) { throw 'Native generation is not deterministic.' }
    }
    $baseline = Get-ConfigValues $source
    foreach ($name in $baseline.Keys) {
        # Explicit native settings and the target-proven DMA startup repair only.
        if ($name -notmatch '^(SECURE_|FLASH_ENCRYPTION_|NVS_ENCRYPTION$|NVS_SEC_|EFUSE_VIRTUAL$|APP_ANTI_ROLLBACK$|BOOTLOADER_APP_(ROLLBACK|ANTI_ROLLBACK)|BOOTLOADER_COMPILER_OPTIMIZATION_SIZE$|BOOTLOADER_LOG_(LEVEL|VERSION|MODE)|LOG_VERSION_[12]$|ESPTOOLPY_NO_STUB$|COMPANION_COTA_|SPIRAM_MALLOC_RESERVE_INTERNAL$)' -and
            $native[$name] -ne $baseline[$name]) { throw "Native profile changed unrelated board setting: $name" }
    }
    Pass 'normal/maintenance native inputs select release encryption, Flash-backed NVS and unchanged unrelated board defaults; deterministic bytes.'
    $pairInput = Join-Path $project 'tests/host/cota_pair_crypto/public-input.json'
    $pairPublic = Read-CotaPairPublicConfig $pairInput
    & $prepare -SourceConfig $source -Overlay $overlay -Output $output -ProjectRoot $project `
        -CotaNativeSecurity -UsbBoardOnly -PairCommissionPublicConfig $pairInput -CotaImageCounter 2 | Out-Null
    $pairValues = Get-ConfigValues $output
    Assert-NativeSecurityConfig $pairValues 2 $false $true -PairPublic $pairPublic
    foreach ($name in @('ESP_CONSOLE_SECONDARY_USB_SERIAL_JTAG','ESP_CONSOLE_USB_SERIAL_JTAG_ENABLED',
        'COMPANION_COTA_FIRST_PROVISION','COMPANION_COTA_NVS_PRESERVE')) {
        $bad = $pairValues.Clone(); $bad[$name] = 'y'
        Assert-Rejected { Assert-NativeSecurityConfig $bad 2 $false $true -PairPublic $pairPublic } "pair conflict $name"
    }
    foreach ($name in @('COMPANION_COTA_PAIR_GENERATION','COMPANION_COTA_PAIR_HOST_PUBLIC',
        'COMPANION_COTA_PAIR_BINDING','COMPANION_COTA_PAIR_KEY_ID','COMPANION_COTA_PAIR_S3_MAC','COMPANION_COTA_PAIR_U5_UID')) {
        $bad = $pairValues.Clone(); $bad[$name] = '0'
        Assert-Rejected { Assert-NativeSecurityConfig $bad 2 $false $true -PairPublic $pairPublic } "pair pin mismatch $name"
    }
    Assert-Rejected { Assert-NativeSecurityConfig $pairValues 2 $false $true } 'unexpected pair mode in ordinary build'
    Assert-Rejected { & $prepare -SourceConfig $source -Overlay $overlay -Output $output -PairCommissionPublicConfig $pairInput } 'pair without native USB'
    Assert-Rejected { & $prepare -SourceConfig $source -Overlay $overlay -Output $output -CotaNativeSecurity -PairCommissionPublicConfig $pairInput } 'pair without USB qualification'
    Assert-Rejected { & $prepare -SourceConfig $source -Overlay $overlay -Output $output -CotaNativeSecurity -UsbBoardOnly -CotaFirstProvision -PairCommissionPublicConfig $pairInput } 'pair with first provision'
    Assert-Rejected { & (Join-Path $PSScriptRoot 'Invoke-Build.ps1') -PairCommissionPublicConfig $pairInput } 'pair development build'
    $invalidPublicPath = $output + '.pair.json'
    try {
        foreach ($name in @('bindingSha256','hostRecipientPoint','generation','keyId')) {
            $badPublic = Get-Content $pairInput -Raw | ConvertFrom-Json
            $badPublic.$name = if ($name -eq 'generation') { 0 } else { '0' * $badPublic.$name.Length }
            $badPublic | ConvertTo-Json | Set-Content $invalidPublicPath -Encoding utf8
            Assert-Rejected { Read-CotaPairPublicConfig $invalidPublicPath } "invalid public $name"
        }
        ([IO.File]::ReadAllText($pairInput).Replace('"schemaVersion": 1,','"schemaVersion": 1, "schemaVersion": 1,')) | Set-Content $invalidPublicPath -Encoding utf8
        Assert-Rejected { Read-CotaPairPublicConfig $invalidPublicPath } 'duplicate public field'
    } finally { if (Test-Path -LiteralPath $invalidPublicPath) { Remove-Item -LiteralPath $invalidPublicPath -Force } }
    & $prepare -SourceConfig $source -Overlay $overlay -Output $output -ProjectRoot $project -CotaNativeSecurity -CotaImageCounter 2 | Out-Null
    Assert-NativeSecurityConfig (Get-ConfigValues $output) 2 $false
    Pass 'exact host-generated public vector, pair-only USB owner, wrong pins/conflicting modes, invalid/duplicate public inputs and ordinary OFF regeneration checked.'
    foreach ($reserve in @('0', '98304')) {
        $bad = $native.Clone(); $bad['SPIRAM_MALLOC_RESERVE_INTERNAL'] = $reserve
        Assert-Rejected { Assert-NativeSecurityConfig $bad 2 $true } "unsafe internal/DMA reserve $reserve"
    }
    Pass 'native inputs retain a 32KiB internal/DMA pool; disabled and failed 96KiB reservations rejected.'
    $badEnabled = @('SECURE_FLASH_ENC_ENABLED', 'SECURE_BOOT', 'NVS_ENCRYPTION', 'NVS_SEC_KEY_PROTECT_USING_FLASH_ENC', 'SECURE_ENABLE_SECURE_ROM_DL_MODE', 'ESPTOOLPY_NO_STUB', 'BOOTLOADER_APP_ROLLBACK_ENABLE')
    $badDisabled = @('SECURE_BOOT_BUILD_SIGNED_BINARIES', 'SECURE_BOOT_INSECURE', 'SECURE_BOOT_ALLOW_JTAG', 'SECURE_BOOT_ALLOW_SHORT_APP_PARTITION', 'SECURE_BOOT_ALLOW_UNUSED_DIGEST_SLOTS', 'SECURE_FLASH_ENCRYPTION_MODE_DEVELOPMENT', 'SECURE_FLASH_UART_BOOTLOADER_ALLOW_ENC', 'SECURE_FLASH_UART_BOOTLOADER_ALLOW_DEC', 'SECURE_FLASH_UART_BOOTLOADER_ALLOW_CACHE', 'SECURE_FLASH_SKIP_WRITE_PROTECTION_CACHE', 'SECURE_INSECURE_ALLOW_DL_MODE', 'SECURE_DISABLE_ROM_DL_MODE', 'NVS_SEC_KEY_PROTECT_USING_HMAC', 'EFUSE_VIRTUAL', 'BOOTLOADER_APP_ANTI_ROLLBACK')
    foreach ($name in $badEnabled + $badDisabled) {
        $bad = $native.Clone()
        $bad[$name] = if ($name -in $badEnabled) { '<unset>' } else { 'y' }
        Assert-Rejected { Assert-NativeSecurityConfig $bad 2 $true } $name
    }
    Assert-Rejected { Assert-NativeSecurityConfig $native 3 $true } 'counter mismatch'
    Assert-Rejected { Assert-NativeSecurityConfig $native 2 $false } 'maintenance mismatch'
    if ((Get-SignedV2Length 1) -ne 8192 -or (Get-SignedV2Length 4096) -ne 8192 -or
        (Get-SignedV2Length 4097) -ne 12288 -or (Get-SignedV2Length 28672) -ne 32768 -or
        (Get-SignedV2Length 28673) -ne 36864) { throw 'Secure Boot v2 signature-sector boundary calculation failed.' }
    Pass '22 unsafe security configurations, counter/maintenance mismatch and signed bootloader sector boundaries checked.'
    foreach ($name in @('BOOTLOADER_WDT_ENABLE', 'BOOTLOADER_REGION_PROTECTION_ENABLE', 'BOOTLOADER_LOG_LEVEL_ERROR', 'BOOTLOADER_COMPILER_OPTIMIZATION_SIZE')) {
        $bad = $native.Clone(); $bad[$name] = '<unset>'
        Assert-Rejected { Assert-NativeSecurityConfig $bad 2 $true } $name
    }
    $bad = $native.Clone(); $bad['BOOTLOADER_LOG_LEVEL'] = '0'
    Assert-Rejected { Assert-NativeSecurityConfig $bad 2 $true } 'disabled bootloader error diagnostics'
    Pass 'compact bootloader retains error diagnostics, watchdog, region protection and all native security checks.'
    foreach ($name in @('LOG_MODE_TEXT', 'BOOTLOADER_LOG_MODE_BINARY', 'COMPILER_OPTIMIZATION_ASSERTIONS_ENABLE')) {
        $bad = $native.Clone(); $bad[$name] = '<unset>'
        Assert-Rejected { Assert-NativeSecurityConfig $bad 2 $true } $name
    }
    foreach ($name in @('LOG_MODE_BINARY', 'BOOTLOADER_LOG_MODE_TEXT', 'COMPILER_OPTIMIZATION_ASSERTIONS_DISABLE', 'COMPILER_OPTIMIZATION_ASSERTIONS_SILENT', 'COMPILER_OPTIMIZATION_CHECKS_SILENT')) {
        $bad = $native.Clone(); $bad[$name] = 'y'
        Assert-Rejected { Assert-NativeSecurityConfig $bad 2 $true } $name
    }
    if ($desktop['LOG_VERSION_1'] -ne 'y' -or $desktop['BOOTLOADER_LOG_MODE_TEXT'] -ne 'y') {
        throw 'Default desktop log version or text mode changed.'
    }
    foreach ($level in @('0', '1')) {
        $bad = $native.Clone(); $bad['COMPILER_OPTIMIZATION_ASSERTION_LEVEL'] = $level
        Assert-Rejected { Assert-NativeSecurityConfig $bad 2 $true } "wrong verbose assertion level $level"
    }
    if ($desktop['COMPILER_OPTIMIZATION_ASSERTIONS_ENABLE'] -ne 'y') { throw 'Default desktop verbose assertions changed.' }
    Pass 'native binary bootloader errors require matching ELF; verbose assertions and ordinary error messages retained; desktop diagnostics unchanged.'
    $emptyShim = Join-Path $fixture 'bootloader\project_elf_src_esp32s3.c'
    $validCommands = @(
        [pscustomobject]@{ file = 'bootloader_start.c'; command = 'gcc -Os -flto -ffat-lto-objects -c bootloader_start.c' },
        [pscustomobject]@{ file = $emptyShim; command = 'gcc -c project_elf_src_esp32s3.c' }
    )
    $compilerEvidence = Get-NativeCompileEvidence -Commands $validCommands -EmptyShimPath $emptyShim -Bootloader
    if ($compilerEvidence.compiledCodeUnits -ne 1 -or $compilerEvidence.sdkEmptyExecutablePlaceholders -ne 1) {
        throw 'Actual code and SDK empty placeholder compile evidence were conflated.'
    }
    foreach ($flags in @('-Os', '-flto', '-ffat-lto-objects', '-flto -ffat-lto-objects -fno-lto')) {
        $badCommands = @([pscustomobject]@{ file = 'bootloader_start.c'; command = "gcc $flags -c bootloader_start.c" })
        Assert-Rejected { Get-NativeCompileEvidence -Commands $badCommands -EmptyShimPath $emptyShim -Bootloader } "actual bootloader flags $flags"
    }
    Assert-Rejected { Get-NativeCompileEvidence -Commands $validCommands -EmptyShimPath $emptyShim } 'application LTO leakage'
    Assert-Rejected { Get-NativeCompileEvidence -Commands @($validCommands[1]) -EmptyShimPath $emptyShim -Bootloader } 'empty-placeholder-only evidence'
    Assert-Rejected { Get-NativeCompileEvidence -Commands $validCommands -EmptyShimPath ($emptyShim + '.wrong') -Bootloader } 'unrecognized placeholder path'
    Pass 'compiler evidence rejects missing/opposing LTO, app leakage, empty-only and unrelated placeholder exemptions.'
    $build = Join-Path $PSScriptRoot 'Invoke-Build.ps1'
    Assert-Rejected { & $build -Environment telesky-esp32-s3-v1 -CotaNativeSecurity } 'native development build'
    Assert-Rejected { & $build -Environment telesky-esp32-s3-v1-release -CotaNativeBootloaderOnly } 'bootloader capacity without native profile'
    Assert-Rejected { & $prepare -SourceConfig $source -Overlay $overlay -Output $output -CotaNativeSecurity -CotaImageCounter 0 } 'counter zero'
    Assert-Rejected { & $prepare -SourceConfig $source -Overlay $overlay -Output (Join-Path $project 'sdkconfig.unsafe') -CotaNativeSecurity } 'non-generated output'
    New-Item -ItemType Directory -Path $fixture | Out-Null
    $pioCore = if ([string]::IsNullOrWhiteSpace($env:PLATFORMIO_CORE_DIR)) {
        Join-Path ([Environment]::GetFolderPath('UserProfile')) '.platformio'
    } else { $env:PLATFORMIO_CORE_DIR }
    $sdkLinkerPath = Join-Path $pioCore 'packages\framework-espidf\components\bootloader\subproject\main\ld\esp32s3\bootloader.ld'
    $sdkLinkerText = [IO.File]::ReadAllText($sdkLinkerPath)
    $linkerAnchor = '    _loader_text_start = ABSOLUTE(.);'
    $nativeLinkerText = $sdkLinkerText.Replace($linkerAnchor, $linkerAnchor + "`n    *ltrans*.o(.literal .text .literal.* .text.*)")
    $linkerFixture = Join-Path $fixture 'native-linker-fixture.ld'
    $mapFixture = Join-Path $fixture 'native-map-fixture.map'
    $validMap = "  0x403cb700 _loader_text_start = ABSOLUTE (.)`n  0x403d1700 _loader_text_end = ABSOLUTE (.)`n  0x3fce2700 _dram_start = ABSOLUTE (.)`n  0x403cb800 call_start_cpu0`n"
    [IO.File]::WriteAllText($linkerFixture, $nativeLinkerText)
    [IO.File]::WriteAllText($mapFixture, $validMap)
    $loaderEvidence = Get-NativeLoaderEvidence $sdkLinkerPath $linkerFixture $mapFixture '-flto -T cota_native_lto.ld'
    if ($loaderEvidence.loaderUsedBytes -ne 0x6000 -or -not $loaderEvidence.startupInLoaderRegion) {
        throw 'Native loader map evidence does not match the protected region.'
    }
    $crlfLinkerText = $nativeLinkerText.Replace("`n", "`r`n")
    [IO.File]::WriteAllText($linkerFixture, $crlfLinkerText)
    $crlfEvidence = Get-NativeLoaderEvidence $sdkLinkerPath $linkerFixture $mapFixture '-flto -T cota_native_lto.ld'
    if ($crlfEvidence.loaderUsedBytes -ne $loaderEvidence.loaderUsedBytes) { throw 'Windows CMake CRLF output changed native loader inspection.' }
    [IO.File]::WriteAllText($linkerFixture, $crlfLinkerText.Replace('bootloader_iram_seg_len = 0x3000;', 'bootloader_iram_seg_len = 0x5000;'))
    Assert-Rejected { Get-NativeLoaderEvidence $sdkLinkerPath $linkerFixture $mapFixture '-flto -T cota_native_lto.ld' } 'CRLF with changed memory region'
    [IO.File]::WriteAllText($linkerFixture, $crlfLinkerText.Replace('*ltrans*.o', '*'))
    Assert-Rejected { Get-NativeLoaderEvidence $sdkLinkerPath $linkerFixture $mapFixture '-flto -T cota_native_lto.ld' } 'CRLF with changed executable selector'
    [IO.File]::WriteAllText($linkerFixture, $nativeLinkerText.Replace("`n", "`r"))
    Assert-Rejected { Get-NativeLoaderEvidence $sdkLinkerPath $linkerFixture $mapFixture '-flto -T cota_native_lto.ld' } 'unsupported bare CR output'
    [IO.File]::WriteAllText($linkerFixture, $nativeLinkerText)
    Pass 'exact LF and Windows CMake CRLF transforms accepted; altered CRLF memory/selector and bare CR rejected.'
    foreach ($linkOptions in @('-flto -T bootloader.ld', '-flto -T cota_native_lto.ld -T bootloader.ld', '-flto')) {
        Assert-Rejected { Get-NativeLoaderEvidence $sdkLinkerPath $linkerFixture $mapFixture $linkOptions } 'missing or competing native linker'
    }
    [IO.File]::WriteAllText($linkerFixture, $nativeLinkerText.Replace('bootloader_iram_seg_len = 0x3000;', 'bootloader_iram_seg_len = 0x5000;'))
    Assert-Rejected { Get-NativeLoaderEvidence $sdkLinkerPath $linkerFixture $mapFixture '-flto -T cota_native_lto.ld' } 'enlarged SDK memory region'
    [IO.File]::WriteAllText($linkerFixture, $nativeLinkerText)
    foreach ($badMap in @($validMap.Replace('0x403d1700', '0x403d2701'), $validMap.Replace('0x403cb800', '0x403c8700'), $validMap.Replace('0x3fce2700', '0x3fce3700'), ($validMap + '  0x403cb700 _loader_text_start'))) {
        [IO.File]::WriteAllText($mapFixture, $badMap)
        Assert-Rejected { Get-NativeLoaderEvidence $sdkLinkerPath $linkerFixture $mapFixture '-flto -T cota_native_lto.ld' } 'overflow, unsafe startup, shifted data or duplicate map symbol'
    }
    Pass 'native loader rejects competing scripts, changed memory regions, overflow, unsafe startup placement, shifted data and ambiguous map evidence.'
    foreach ($name in @('platformio.ini', 'CMakeLists.txt', 'sdkconfig.telesky-esp32-s3', 'sdkconfig.cota-release.defaults')) {
        Copy-Item -LiteralPath (Join-Path $project $name) -Destination (Join-Path $fixture $name)
    }
    $bindingTokens = $null; $bindingErrors = $null
    $bindingAst = [Management.Automation.Language.Parser]::ParseFile($build, [ref]$bindingTokens, [ref]$bindingErrors)
    if ($bindingErrors.Count -gt 0) { throw 'Public native build has PowerShell parse errors.' }
    $bindingDefinition = @($bindingAst.FindAll({ param($node) $node -is [Management.Automation.Language.FunctionDefinitionAst] -and $node.Name -eq 'Set-NativeSdkconfigPath' }, $true))
    if ($bindingDefinition.Count -ne 1) { throw 'Public native SDK path binding is missing.' }
    . ([scriptblock]::Create($bindingDefinition[0].Extent.Text))
    Set-NativeSdkconfigPath $fixture | Out-Null
    $boundIni = [IO.File]::ReadAllText((Join-Path $fixture 'platformio.ini'))
    $expectedConfig = [IO.Path]::GetFullPath((Join-Path $fixture '.pio\config\sdkconfig.cota-release')).Replace('\', '/')
    if (-not $boundIni.Contains('board_build.esp-idf.sdkconfig_path = ' + $expectedConfig) -or
        -not $boundIni.Contains('board_build.esp-idf.sdkconfig_path = sdkconfig.telesky-esp32-s3')) {
        throw 'Native SDK absolute-path binding changed the development profile or missed the release profile.'
    }
    Assert-Rejected { Set-NativeSdkconfigPath $fixture } 'ambiguous/repeated native binding'
    $resolverDefinition = @($bindingAst.FindAll({ param($node) $node -is [Management.Automation.Language.FunctionDefinitionAst] -and $node.Name -eq 'Resolve-S3SdkconfigPath' }, $true))
    if ($resolverDefinition.Count -ne 1) { throw 'Actual SDK path resolution is missing.' }
    . ([scriptblock]::Create($resolverDefinition[0].Extent.Text))
    $expectedResolved = [IO.Path]::GetFullPath($expectedConfig)
    if ((Resolve-S3SdkconfigPath $fixture $expectedConfig) -ne $expectedResolved -or
        (Resolve-S3SdkconfigPath $fixture '.pio/config/sdkconfig.cota-release') -ne $expectedResolved) {
        throw 'Native absolute and relative paths do not resolve to the same SDK configuration.'
    }
    Assert-Rejected { Resolve-S3SdkconfigPath $fixture (Join-Path $project 'sdkconfig.telesky-esp32-s3') } 'external SDK path'
    Pass 'actual public isolated native SDK path binds app and bootloader to one absolute configuration; development path preserved.'
    $optimizationDefinition = @($bindingAst.FindAll({ param($node) $node -is [Management.Automation.Language.FunctionDefinitionAst] -and $node.Name -eq 'Set-NativeBootloaderOptimization' }, $true))
    if ($optimizationDefinition.Count -ne 1) { throw 'Native isolated bootloader optimization is missing.' }
    . ([scriptblock]::Create($optimizationDefinition[0].Extent.Text))
    $appCmakePath = Join-Path $fixture 'CMakeLists.txt'
    $appCmakeHash = (Get-FileHash -LiteralPath $appCmakePath -Algorithm SHA256).Hash
    Set-NativeBootloaderOptimization -SnapshotRoot $fixture -RepositoryRoot $project | Out-Null
    $boundCmake = [IO.File]::ReadAllText((Join-Path $fixture 'bootloader_components\cota_native_optimization\CMakeLists.txt'))
    if (-not $boundCmake.Contains('idf_build_set_property(C_COMPILE_OPTIONS "-flto" APPEND)') -or
        -not $boundCmake.Contains('idf_build_set_property(CXX_COMPILE_OPTIONS "-ffat-lto-objects" APPEND)') -or
        -not $boundCmake.Contains('list(REMOVE_ITEM cota_native_link_options "-fno-lto")') -or
        -not $boundCmake.Contains('idf_build_set_property(LINK_OPTIONS "-flto" APPEND)') -or
        (Get-FileHash -LiteralPath $appCmakePath -Algorithm SHA256).Hash -ne $appCmakeHash) {
        throw 'Native isolated component flags or application CMake preservation failed.'
    }
    Assert-Rejected { Set-NativeBootloaderOptimization -SnapshotRoot $fixture -RepositoryRoot $project } 'repeated bootloader optimization'
    Assert-Rejected { Set-NativeBootloaderOptimization -SnapshotRoot $project -RepositoryRoot $project } 'original source bootloader optimization'
    Assert-Rejected { Set-NativeBootloaderOptimization -SnapshotRoot $fixture -RepositoryRoot '' } 'missing repository root'
    Pass 'bootloader-only GCC LTO uses a supported isolated config-only component; app CMake unchanged, repeated/original-source mutations rejected.'
    $fixtureSource = Join-Path $fixture 'sdkconfig.telesky-esp32-s3'
    $fixtureOverlay = Join-Path $fixture 'sdkconfig.cota-release.defaults'
    $fixtureOutput = Join-Path $fixture '.pio\config\sdkconfig.cota-release'
    [IO.File]::AppendAllText($fixtureOverlay, "CONFIG_SECURE_BOOT_ALLOW_JTAG=y`n", [Text.UTF8Encoding]::new($false))
    Assert-Rejected { & $prepare -SourceConfig $fixtureSource -Overlay $fixtureOverlay -Output $fixtureOutput -ProjectRoot $fixture -CotaNativeSecurity } 'unsafe overlay'
    Copy-Item -LiteralPath $overlay -Destination $fixtureOverlay -Force
    [IO.File]::AppendAllText($fixtureSource, "`nCONFIG_SECURE_BOOT_SIGNING_KEY=`"fixture-only.pem`"`n", [Text.UTF8Encoding]::new($false))
    Assert-Rejected { & $prepare -SourceConfig $fixtureSource -Overlay $fixtureOverlay -Output $fixtureOutput -ProjectRoot $fixture -CotaNativeSecurity } 'private signing key input'
    if (Test-Path -LiteralPath $fixtureOutput) { throw 'Rejected unsafe input left generated output.' }
    Pass 'public development/native routing, invalid counter/path, unsafe overlay and private signing reference fail before output/hardware.'
    for ($i = 0; $i -lt 2; $i++) {
        if ((Get-FileHash -LiteralPath @($source, $overlay)[$i] -Algorithm SHA256).Hash -ne $inputHashes[$i]) { throw 'Native tests changed original configuration inputs.' }
    }
    Pass 'original sdkconfig and release overlay byte hashes preserved; no signing or hardware effects.'
    if (-not [string]::IsNullOrWhiteSpace($LogPath)) {
        New-Item -ItemType Directory -Force -Path (Split-Path -Parent ([IO.Path]::GetFullPath($LogPath))) | Out-Null
        $lines | Set-Content -Encoding utf8 -LiteralPath $LogPath
    }
    $global:LASTEXITCODE = 0
}
finally {
    if (Test-Path -LiteralPath $output -PathType Leaf) { Remove-Item -LiteralPath $output -Force }
    if (Test-Path -LiteralPath $fixture -PathType Container) {
        $expectedParent = [IO.Path]::GetFullPath((Join-Path $project '.pio'))
        if ([IO.Path]::GetFullPath((Split-Path -Parent $fixture)) -ne $expectedParent -or
            (Split-Path -Leaf $fixture) -notmatch '^cota-release-source-s3-cota-native-security-20261005-fixture-[0-9a-f]{32}$') {
            throw 'Refusing cleanup outside the exact generated native test fixture.'
        }
        Remove-Item -LiteralPath $fixture -Recurse -Force
    }
}
