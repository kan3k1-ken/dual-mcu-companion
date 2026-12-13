[CmdletBinding()]
param(
    [string]$LogPath,
    [string]$Environment = 'telesky-esp32-s3-v1',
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
    [switch]$CotaNativeBootloaderOnly,
    [switch]$UsbBoardOnly,
    [string]$PairCommissionPublicConfig = '',
    [string]$CotaRemoteRelayUrl = '',
    [string]$CotaRemoteRelayNonce = '',
    [string]$IsolatedProjectRoot,
    [string]$DevelopmentProjectRoot,
    [string]$ExpectedSourceCommit,
    [string]$ExpectedSourceArchiveSha256
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'Read-CotaPairPublicConfig.ps1')
$pairPublic = Read-CotaPairPublicConfig $PairCommissionPublicConfig
if ($CotaRemoteRelayUrl -ne '' -or $CotaRemoteRelayNonce -ne '') {
    if ($CotaRemoteRelayUrl -cnotmatch '^https://[a-z0-9]+(?:[.-][a-z0-9]+)*(?:/[A-Za-z0-9_-]+)*$' -or
        $CotaRemoteRelayUrl.Length -gt 192 -or $CotaRemoteRelayNonce -cnotmatch '^[0-9a-f]{32}$' -or
        $Environment -ne 'telesky-esp32-s3-v1-release' -or -not $CotaNativeSecurity -or -not $UsbBoardOnly -or
        $CotaNativeBootloaderOnly -or $null -ne $pairPublic -or $CotaFirstProvision -or $CotaNvsPreserve -or
        $CotaStorageWitness -or $CotaStorageSnapshot -or $CotaFeKeyInstall) {
        throw 'Remote relay requires public HTTPS URL/nonce and exclusive normal native USB release.'
    }
}
$pairPublicPath = ''
$pairPublicSha256 = ''
if ($null -ne $pairPublic) {
    if ($Environment -ne 'telesky-esp32-s3-v1-release' -or -not $CotaNativeSecurity -or -not $UsbBoardOnly -or
        $CotaNativeBootloaderOnly -or $CotaFirstProvision -or $CotaNvsPreserve -or $CotaStorageWitness -or $CotaStorageSnapshot -or $CotaFeKeyInstall) {
        throw 'Pair maintenance requires an exclusive full native Release USB build.'
    }
    $pairPublicPath = [IO.Path]::GetFullPath($PairCommissionPublicConfig)
    $pairPublicSha256 = (Get-FileHash -LiteralPath $pairPublicPath -Algorithm SHA256).Hash.ToLowerInvariant()
}
function Assert-CotaImageCounterSelection {
    param([string]$BuildEnvironment, [int]$Counter)
    if ($Counter -ne 1 -and $BuildEnvironment -ne 'telesky-esp32-s3-v1-release') {
        throw 'A non-default COTA image counter is valid only for the S3 release profile.'
    }
}
Assert-CotaImageCounterSelection -BuildEnvironment $Environment -Counter $CotaImageCounter
if ($UsbBoardOnly -and $Environment -ne 'telesky-esp32-s3-v1-release') {
    throw 'USB OTA qualification requires the explicit isolated S3 release profile.'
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
if ($CotaNvsPreserve -and ($Environment -ne 'telesky-esp32-s3-v1-release' -or
        $CotaFirstProvision -or $CotaNativeSecurity -or $CotaNativeBootloaderOnly)) {
    throw 'NVS preservation requires an exclusive pre-security release maintenance profile.'
}
if ($CotaFirstProvision -and $Environment -ne 'telesky-esp32-s3-v1-release') {
    throw 'COTA first provisioning is valid only for the explicit release maintenance profile.'
}
if ($CotaNativeSecurity -and $Environment -ne 'telesky-esp32-s3-v1-release') {
    throw 'COTA native security is valid only for the explicit release profile.'
}
if ($CotaNativeBootloaderOnly -and -not $CotaNativeSecurity) {
    throw 'A native bootloader capacity build requires the explicit native security profile.'
}
function Invoke-NativeBuildInspection([switch]$BootloaderOnly) {
    $nativeChecker = Join-Path $buildToolsRoot 'Test-CotaNativeSecurityBuild.ps1'
    $nativeCheckerHash = (Get-FileHash -LiteralPath $nativeChecker -Algorithm SHA256).Hash.ToLowerInvariant()
    $checkerRecord = "COTA_NATIVE_BUILD_CHECKER_SHA256=$nativeCheckerHash"
    Write-Output $checkerRecord
    [IO.File]::AppendAllText($LogPath, $checkerRecord + "`n", [Text.UTF8Encoding]::new($false))
    $reportName = if ($BootloaderOnly) { 'native-bootloader-build.json' } else { 'native-security-build.json' }
    try {
        & $nativeChecker -ProjectRoot $targetRoot -BuildRoot $pioBuildRoot `
            -ExpectedSourceCommit $ExpectedSourceCommit -CotaImageCounter $CotaImageCounter `
            -CotaFirstProvision:$CotaFirstProvision.IsPresent -BootloaderOnly:$BootloaderOnly.IsPresent `
            -UsbBoardOnly:$UsbBoardOnly.IsPresent `
            -PairCommissionPublicConfig $pairPublicPath `
            -ReportPath (Join-Path (Split-Path -Parent $LogPath) $reportName) `
            2>&1 | Tee-Object -FilePath $LogPath -Append
    }
    catch {
        [IO.File]::AppendAllText($LogPath, ('COTA_NATIVE_BUILD_CHECK_FAILED=' + $_.Exception.Message + "`n"), [Text.UTF8Encoding]::new($false))
        throw
    }
}
function Set-NativeSdkconfigPath([string]$SnapshotRoot) {
    # IDF's bootloader CMake project has a different source directory. An
    # unqualified SDKCONFIG would silently select/create a framework-local file.
    $projectFile = Join-Path $SnapshotRoot 'platformio.ini'
    $text = [IO.File]::ReadAllText($projectFile)
    $pattern = '(?m)^board_build\.esp-idf\.sdkconfig_path = \.pio/config/sdkconfig\.cota-release\r?$'
    if ([regex]::Matches($text, $pattern).Count -ne 1) { throw 'Native SDK configuration path binding must select exactly one release environment.' }
    $before = (Get-FileHash -LiteralPath $projectFile -Algorithm SHA256).Hash.ToLowerInvariant()
    $absoluteConfig = [IO.Path]::GetFullPath((Join-Path $SnapshotRoot '.pio\config\sdkconfig.cota-release')).Replace('\', '/')
    $bound = [regex]::Replace($text, $pattern, ('board_build.esp-idf.sdkconfig_path = ' + $absoluteConfig))
    [IO.File]::WriteAllText($projectFile, $bound, [Text.UTF8Encoding]::new($false))
    $after = (Get-FileHash -LiteralPath $projectFile -Algorithm SHA256).Hash.ToLowerInvariant()
    return "COTA_NATIVE_SDKCONFIG_BINDING=$absoluteConfig;platformio-input-sha256=$before;platformio-bound-sha256=$after"
}
function Resolve-S3SdkconfigPath([string]$ProjectRoot, [string]$ConfigPath) {
    $project = [IO.Path]::GetFullPath($ProjectRoot)
    $resolved = if ([IO.Path]::IsPathRooted($ConfigPath)) {
        [IO.Path]::GetFullPath($ConfigPath)
    } else { [IO.Path]::GetFullPath((Join-Path $project $ConfigPath)) }
    if (-not $resolved.StartsWith($project.TrimEnd('\') + '\', [StringComparison]::OrdinalIgnoreCase)) {
        throw "Refusing sdkconfig outside the S3 project: $resolved"
    }
    return $resolved
}
function Set-NativeBootloaderOptimization([string]$SnapshotRoot, [string]$RepositoryRoot) {
    if ([string]::IsNullOrWhiteSpace($SnapshotRoot) -or [string]::IsNullOrWhiteSpace($RepositoryRoot)) {
        throw 'Native bootloader optimization requires explicit snapshot and repository roots.'
    }
    $repository = [IO.Path]::GetFullPath($RepositoryRoot)
    $snapshot = [IO.Path]::GetFullPath($SnapshotRoot)
    if ([IO.Path]::GetFullPath((Split-Path -Parent $snapshot)) -ne (Join-Path $repository '.pio') -or
        (Split-Path -Leaf $snapshot) -notmatch '^cota-release-source-[A-Za-z0-9._-]+$') {
        throw 'Native bootloader optimization requires a clean isolated source snapshot.'
    }
    $componentRoot = Join-Path $snapshot 'bootloader_components\cota_native_optimization'
    if (Test-Path -LiteralPath $componentRoot) {
        throw 'Native bootloader optimization must not overwrite an existing component.'
    }
    $appCmakeHash = (Get-FileHash -LiteralPath (Join-Path $snapshot 'CMakeLists.txt') -Algorithm SHA256).Hash.ToLowerInvariant()
    # PlatformIO separately configures the bootloader and ignores app
    # EXTRA_CMAKE_ARGS. Both it and IDF discover PROJECT_SOURCE_DIR components.
    $binding = @(
        '# COTA_NATIVE_BOOTLOADER_LTO: native isolated bootloader only',
        'idf_component_register()',
        'if(NOT BOOTLOADER_BUILD OR NOT NON_OS_BUILD)',
        '    message(FATAL_ERROR "Native optimization is bootloader-only")',
        'endif()',
        'idf_build_set_property(C_COMPILE_OPTIONS "-flto" APPEND)',
        'idf_build_set_property(C_COMPILE_OPTIONS "-ffat-lto-objects" APPEND)',
        'idf_build_set_property(CXX_COMPILE_OPTIONS "-flto" APPEND)',
        'idf_build_set_property(CXX_COMPILE_OPTIONS "-ffat-lto-objects" APPEND)',
        '# PlatformIO sorts linker flags, so opposing options cannot coexist.',
        'idf_build_get_property(cota_native_link_options LINK_OPTIONS)',
        'list(REMOVE_ITEM cota_native_link_options "-fno-lto")',
        'idf_build_set_property(LINK_OPTIONS "${cota_native_link_options}")',
        'idf_build_set_property(LINK_OPTIONS "-flto" APPEND)',
        '# SDK archive-name selectors cannot recognize GCC cross-unit objects.',
        '# Bind after the SDK adds its default script at the end of project().',
        'function(cota_native_bind_lto_linker)',
        '    idf_component_get_property(cota_native_dir cota_native_optimization COMPONENT_DIR)',
        '    set(cota_native_sdk_script "${IDF_PATH}/components/bootloader/subproject/main/ld/esp32s3/bootloader.ld")',
        '    file(SHA256 "${cota_native_sdk_script}" cota_native_sdk_sha256)',
        '    if(NOT cota_native_sdk_sha256 STREQUAL "45cda21b3c7744049559446d2360209ce1d935cd3fa66b5374453e05cd62b576")',
        '        message(FATAL_ERROR "Unreviewed native bootloader linker source")',
        '    endif()',
        '    file(READ "${cota_native_sdk_script}" cota_native_sdk_text)',
        '    string(REPLACE "    _loader_text_start = ABSOLUTE(.);" "    _loader_text_start = ABSOLUTE(.);\n    *ltrans*.o(.literal .text .literal.* .text.*)" cota_native_lto_text "${cota_native_sdk_text}")',
        '    file(WRITE "${cota_native_dir}/cota_native_lto.ld" "${cota_native_lto_text}")',
        '    get_target_property(cota_native_main_options __idf_main INTERFACE_LINK_OPTIONS)',
        '    if(NOT "SHELL:-T bootloader.ld" IN_LIST cota_native_main_options)',
        '        message(FATAL_ERROR "Expected SDK bootloader linker binding missing")',
        '    endif()',
        '    list(REMOVE_ITEM cota_native_main_options "SHELL:-T bootloader.ld")',
        '    set_property(TARGET __idf_main PROPERTY INTERFACE_LINK_OPTIONS "${cota_native_main_options}")',
        '    target_linker_script(__idf_main INTERFACE "${cota_native_dir}/cota_native_lto.ld")',
        'endfunction()',
        'cmake_language(DEFER DIRECTORY "${CMAKE_SOURCE_DIR}" CALL cota_native_bind_lto_linker)'
    ) -join "`n"
    New-Item -ItemType Directory -Path $componentRoot | Out-Null
    $componentFile = Join-Path $componentRoot 'CMakeLists.txt'
    [IO.File]::WriteAllText($componentFile, $binding + "`n", [Text.UTF8Encoding]::new($false))
    $componentHash = (Get-FileHash -LiteralPath $componentFile -Algorithm SHA256).Hash.ToLowerInvariant()
    return "COTA_NATIVE_BOOTLOADER_LTO=true;component-sha256=$componentHash;app-cmake-unchanged-sha256=$appCmakeHash"
}
$integrationRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$leaseModule = Join-Path $integrationRoot 'tools\lib\workspace\WorkspaceLease.psm1'; Import-Module $leaseModule -Force
$leaseRunId = if ([string]::IsNullOrWhiteSpace($env:EMBEDDED_VERIFICATION_RUN_ID)) { 's3-build-' + [DateTime]::UtcNow.ToString('yyyyMMddHHmmssfff') } else { $env:EMBEDDED_VERIFICATION_RUN_ID }
$leaseTaskId = if ([string]::IsNullOrWhiteSpace($env:EMBEDDED_TASK_ID)) { 's3-direct-build' } else { $env:EMBEDDED_TASK_ID }
$lease = $null
$previousRegistryUrl = $env:IDF_COMPONENT_REGISTRY_URL
$previousStorageUrl = $env:IDF_COMPONENT_STORAGE_URL
$previousIdfBuildV2 = $env:IDF_BUILD_V2
$previousSharedSourceRoot = $env:COMPANION_S3_SHARED_SOURCE_ROOT
$previousDependencyConfig = $env:COMPANION_S3_DEPENDENCY_SDKCONFIG
$previousReleaseVersion = $env:COMPANION_S3_RELEASE_VERSION
$previousReleaseCommit = $env:COMPANION_S3_RELEASE_COMMIT
$previousReleaseCounter = $env:COMPANION_S3_RELEASE_COUNTER
if ([string]::IsNullOrWhiteSpace($IsolatedProjectRoot) -and
    [string]::IsNullOrWhiteSpace($DevelopmentProjectRoot)) {
    $lease = Enter-WorkspaceLease -Lane s3 -Resource build -TaskId $leaseTaskId -RunId $leaseRunId -LockRoot (Join-Path $integrationRoot 'artifacts\s3\locks') -FailFast
}
try {
if ([string]::IsNullOrWhiteSpace($LogPath)) { $LogPath = Join-Path $integrationRoot 'artifacts\s3\build\latest.log' }
$LogPath = [IO.Path]::GetFullPath($LogPath)
New-Item -ItemType Directory -Force -Path (Split-Path -Parent $LogPath) | Out-Null
$environmentRoot = (& (Join-Path $integrationRoot 'tools\Resolve-EmbeddedEnvironment.ps1')).Trim()
$runner = Join-Path $environmentRoot 'tools\Invoke-EmbeddedBuild.ps1'
$powershell = (& (Join-Path $environmentRoot 'tools\Get-EmbeddedPowerShellPath.ps1')).Trim()
$repositoryRoot = Join-Path $integrationRoot 's3'
$targetRoot = $repositoryRoot
if (-not [string]::IsNullOrWhiteSpace($IsolatedProjectRoot)) {
    $targetRoot = [IO.Path]::GetFullPath($IsolatedProjectRoot)
    $pioRoot = [IO.Path]::GetFullPath((Join-Path $repositoryRoot '.pio'))
    if ($Environment -notmatch '^[A-Za-z0-9._-]+$' -or
        -not [string]::Equals([IO.Path]::GetFullPath((Split-Path -Parent $targetRoot)), $pioRoot, [StringComparison]::OrdinalIgnoreCase) -or
        (Split-Path -Leaf $targetRoot) -notmatch '^cota-release-source-[A-Za-z0-9._-]+$' -or
        $ExpectedSourceCommit -notmatch '^[0-9a-f]{40}$' -or
        $ExpectedSourceArchiveSha256 -notmatch '^[0-9a-f]{64}$' -or
        -not (Test-Path -LiteralPath (Join-Path $targetRoot 'platformio.ini') -PathType Leaf)) {
        throw "Refusing an invalid isolated COTA release build root: $targetRoot"
    }
    $parentHead = (& git -C $repositoryRoot rev-parse HEAD 2>&1 | Out-String).Trim()
    $snapshotHead = (& git -C $targetRoot rev-parse HEAD 2>&1 | Out-String).Trim()
    $parentStatus = @(& git -C $repositoryRoot status --porcelain=v1 --untracked-files=all 2>&1)
    if ($LASTEXITCODE -ne 0 -or $parentStatus.Count -gt 0 -or
        $parentHead -ne $ExpectedSourceCommit -or $snapshotHead -ne $ExpectedSourceCommit) {
        throw 'The isolated COTA release source no longer matches the clean recorded S3 HEAD.'
    }
    if (Test-Path -LiteralPath (Join-Path $targetRoot '.git')) {
        throw 'A release archive must not contain independent or masked Git metadata.'
    }
    $env:COMPANION_S3_RELEASE_COMMIT = $ExpectedSourceCommit
    $env:COMPANION_S3_RELEASE_COUNTER = [string]$CotaImageCounter
    $env:COMPANION_S3_RELEASE_VERSION = "s3-cota-c$CotaImageCounter-g$($ExpectedSourceCommit.Substring(0,12))"
    $env:IDF_COMPONENT_REGISTRY_URL = 'http://127.0.0.1:9'
    $env:IDF_COMPONENT_STORAGE_URL = 'http://127.0.0.1:9'
    $env:IDF_BUILD_V2 = 'y'
    $env:COMPANION_S3_SHARED_SOURCE_ROOT = Join-Path $targetRoot '.companion-shared'
    $env:COMPANION_S3_DEPENDENCY_SDKCONFIG = Join-Path $targetRoot '.pio\config\sdkconfig.cota-release.dependencies.json'
    if ($Environment -ne 'telesky-esp32-s3-v1-release') {
        $env:COMPANION_S3_DEPENDENCY_SDKCONFIG = Join-Path $targetRoot '.pio\config\sdkconfig.cota-development.dependencies.json'
    }
    foreach ($requiredSharedDirectory in @('contracts', 'third_party\slvdev_esp32_ai\runtime')) {
        if (-not (Test-Path -LiteralPath (Join-Path $env:COMPANION_S3_SHARED_SOURCE_ROOT $requiredSharedDirectory) -PathType Container)) {
            throw "Required frozen shared input directory was not found: $requiredSharedDirectory"
        }
    }
}
elseif (-not [string]::IsNullOrWhiteSpace($DevelopmentProjectRoot)) {
    $targetRoot = [IO.Path]::GetFullPath($DevelopmentProjectRoot)
    $pioRoot = [IO.Path]::GetFullPath((Join-Path $repositoryRoot '.pio'))
    if ($Environment -eq 'telesky-esp32-s3-v1-release' -or
        -not [string]::Equals([IO.Path]::GetFullPath((Split-Path -Parent $targetRoot)), $pioRoot, [StringComparison]::OrdinalIgnoreCase) -or
        (Split-Path -Leaf $targetRoot) -notmatch '^development-build-source-[A-Za-z0-9._-]+$' -or
        -not (Test-Path -LiteralPath (Join-Path $targetRoot 'platformio.ini') -PathType Leaf)) {
        throw "Refusing an invalid S3 development build source: $targetRoot"
    }
    $env:IDF_COMPONENT_REGISTRY_URL = 'http://127.0.0.1:9'
    $env:IDF_COMPONENT_STORAGE_URL = 'http://127.0.0.1:9'
    $env:IDF_BUILD_V2 = 'y'
    $env:COMPANION_S3_RELEASE_VERSION = $null
    $env:COMPANION_S3_RELEASE_COMMIT = $null
    $env:COMPANION_S3_RELEASE_COUNTER = $null
    $env:COMPANION_S3_SHARED_SOURCE_ROOT = Join-Path $targetRoot '.companion-shared'
    $env:COMPANION_S3_DEPENDENCY_SDKCONFIG = Join-Path $targetRoot '.pio\config\sdkconfig.cota-development.dependencies.json'
    foreach ($requiredSharedDirectory in @('contracts', 'third_party\slvdev_esp32_ai\runtime')) {
        if (-not (Test-Path -LiteralPath (Join-Path $env:COMPANION_S3_SHARED_SOURCE_ROOT $requiredSharedDirectory) -PathType Container)) {
            throw "Required staged shared input directory was not found: $requiredSharedDirectory"
        }
    }
}
else {
    # An inherited release snapshot path must never redirect a development build.
    $env:COMPANION_S3_SHARED_SOURCE_ROOT = $null
    $env:COMPANION_S3_DEPENDENCY_SDKCONFIG = $null
    $env:COMPANION_S3_RELEASE_VERSION = $null
    $env:COMPANION_S3_RELEASE_COMMIT = $null
    $env:COMPANION_S3_RELEASE_COUNTER = $null
}
$buildToolsRoot = Join-Path $targetRoot 'tools'
if (($CotaNativeSecurity -or $CotaNvsPreserve) -and -not [string]::IsNullOrWhiteSpace($IsolatedProjectRoot)) {
    $bindingRecord = Set-NativeSdkconfigPath -SnapshotRoot $targetRoot
    Write-Output $bindingRecord
    [IO.File]::AppendAllText($LogPath, $bindingRecord + "`n", [Text.UTF8Encoding]::new($false))
    if ($CotaNativeSecurity) {
        $optimizationRecord = Set-NativeBootloaderOptimization -SnapshotRoot $targetRoot -RepositoryRoot $repositoryRoot
        Write-Output $optimizationRecord
        [IO.File]::AppendAllText($LogPath, $optimizationRecord + "`n", [Text.UTF8Encoding]::new($false))
    }
}

if ($Environment -notmatch '^[A-Za-z0-9._-]+$') {
    throw 'The S3 public build requires an explicit PlatformIO environment.'
}

# Normal development builds compile a copy of the current working tree. This
# preserves existing edits while keeping Component Manager writes out of them.
if (-not [string]::IsNullOrWhiteSpace($Environment) -and
    [string]::IsNullOrWhiteSpace($IsolatedProjectRoot) -and
    [string]::IsNullOrWhiteSpace($DevelopmentProjectRoot) -and
    $Environment -ne 'telesky-esp32-s3-v1-release') {
    $sourceSnapshotBuilder = Join-Path $buildToolsRoot 'New-DevelopmentBuildSource.ps1'
    $snapshotRoot = Join-Path $repositoryRoot ('.pio\development-build-source-' + $leaseRunId)
    $snapshot = & $sourceSnapshotBuilder -ProjectRoot $repositoryRoot `
        -Destination $snapshotRoot -LogPath $LogPath
    $snapshotRecord = "S3_DEVELOPMENT_SOURCE_SNAPSHOT=$($snapshot.ProjectRoot)"
    Write-Output $snapshotRecord
    [IO.File]::AppendAllText($LogPath, $snapshotRecord + "`n", [Text.UTF8Encoding]::new($false))
    $developmentBuildExit = 0
    & $powershell -NoProfile -ExecutionPolicy Bypass -File $PSCommandPath `
        -Environment $Environment -LogPath $LogPath -CotaImageCounter $CotaImageCounter `
        -DevelopmentProjectRoot $snapshot.ProjectRoot
    $developmentBuildExit = $LASTEXITCODE
    if ($developmentBuildExit -ne 0) { exit $developmentBuildExit }
    exit 0
}

# Component Manager may reconstruct a cached package before failing on a
# protected Kconfig. Never let any normal profile do that in the source tree.
# Reuse the clean-commit archive and frozen shared-input isolation for all builds.
if (-not [string]::IsNullOrWhiteSpace($Environment) -and
    [string]::IsNullOrWhiteSpace($IsolatedProjectRoot) -and
    [string]::IsNullOrWhiteSpace($DevelopmentProjectRoot)) {
    $sourceSnapshotBuilder = Join-Path $buildToolsRoot 'New-IsolatedBuildSource.ps1'
    $snapshotRoot = Join-Path $repositoryRoot ('.pio\cota-release-source-' + $leaseRunId)
    $snapshot = & $sourceSnapshotBuilder -ProjectRoot $repositoryRoot -Destination $snapshotRoot
    $snapshotPairPublic = ''
    if ($null -ne $pairPublic) {
        $snapshotPairPublic = Join-Path $snapshot.ProjectRoot '.pio/config/pair-commission-public.json'
        New-Item -ItemType Directory -Force -Path (Split-Path -Parent $snapshotPairPublic) | Out-Null
        [IO.File]::WriteAllBytes($snapshotPairPublic, [IO.File]::ReadAllBytes($pairPublicPath))
        if ((Get-FileHash $snapshotPairPublic -Algorithm SHA256).Hash.ToLowerInvariant() -cne $pairPublicSha256) {
            throw 'Pair public input changed while freezing the clean snapshot.'
        }
    }
    $repositoryKconfig = Join-Path $repositoryRoot 'managed_components\espressif__esp_board_manager\gen_codes\Kconfig.in'
    $repositoryDependenciesLock = Join-Path $repositoryRoot 'dependencies.lock'
    $repositoryKconfigHash = (Get-FileHash -LiteralPath $repositoryKconfig -Algorithm SHA256).Hash
    $repositoryDependenciesHash = (Get-FileHash -LiteralPath $repositoryDependenciesLock -Algorithm SHA256).Hash
    $snapshotRecord = "COTA_BUILD_PROFILE=$Environment`nCOTA_RELEASE_SOURCE_SNAPSHOT=$($snapshot.ProjectRoot)`nCOTA_RELEASE_SOURCE_COMMIT=$($snapshot.Commit)`nCOTA_RELEASE_SOURCE_ARCHIVE_SHA256=$($snapshot.ArchiveSha256)"
    if ($Environment -eq 'telesky-esp32-s3-v1-release') {
        $releaseSdkconfigScript = Join-Path $repositoryRoot 'tools\Prepare-CotaReleaseSdkconfig.ps1'
        $buildToolHash = (Get-FileHash -LiteralPath $PSCommandPath -Algorithm SHA256).Hash.ToLowerInvariant()
        $sdkconfigToolHash = (Get-FileHash -LiteralPath $releaseSdkconfigScript -Algorithm SHA256).Hash.ToLowerInvariant()
        $snapshotRecord += "`nCOTA_RELEASE_IMAGE_COUNTER=$CotaImageCounter"
        $snapshotRecord += "`nCOTA_FIRST_PROVISION=$($CotaFirstProvision.IsPresent.ToString().ToLowerInvariant())"
        $snapshotRecord += "`nCOTA_NVS_PRESERVE=$($CotaNvsPreserve.IsPresent.ToString().ToLowerInvariant())"
        $snapshotRecord += "`nCOTA_STORAGE_WITNESS=$($CotaStorageWitness.IsPresent.ToString().ToLowerInvariant())"
        $snapshotRecord += "`nCOTA_STORAGE_SNAPSHOT=$($CotaStorageSnapshot.IsPresent.ToString().ToLowerInvariant())"
        $snapshotRecord += "`nCOTA_SNAPSHOT_PUBLIC_RECIPIENT=$CotaSnapshotRecipient"
        $snapshotRecord += "`nCOTA_FE_KEY_INSTALL=$($CotaFeKeyInstall.IsPresent.ToString().ToLowerInvariant())"
        $snapshotRecord += "`nCOTA_FE_INSTALL_PUBLIC_RECIPIENT=$CotaFeInstallRecipient"
        $snapshotRecord += "`nCOTA_FE_INSTALL_BINDING=$CotaFeInstallBinding"
        $snapshotRecord += "`nCOTA_NATIVE_SECURITY=$($CotaNativeSecurity.IsPresent.ToString().ToLowerInvariant())"
        $snapshotRecord += "`nCOTA_NATIVE_BOOTLOADER_ONLY=$($CotaNativeBootloaderOnly.IsPresent.ToString().ToLowerInvariant())"
        $snapshotRecord += "`nCOTA_USB_BOARD_ONLY=$($UsbBoardOnly.IsPresent.ToString().ToLowerInvariant())"
        $snapshotRecord += "`nCOTA_PAIR_PUBLIC_CONFIG_SHA256=$pairPublicSha256"
        $snapshotRecord += "`nCOTA_REMOTE_RELAY_URL=$CotaRemoteRelayUrl"
        $snapshotRecord += "`nCOTA_REMOTE_RELAY_NONCE=$CotaRemoteRelayNonce"
        $snapshotRecord += "`nCOTA_RELEASE_BUILD_TOOL_SHA256=$buildToolHash"
        $snapshotRecord += "`nCOTA_RELEASE_SDKCONFIG_TOOL_SHA256=$sdkconfigToolHash"
    }
    [IO.File]::AppendAllText($LogPath, $snapshotRecord + "`n", [Text.UTF8Encoding]::new($false))
    foreach ($sharedInput in $snapshot.SharedInputs) {
        [IO.File]::AppendAllText($LogPath,
            "COTA_RELEASE_SHARED_INPUT=$($sharedInput.RelativePath);sha256=$($sharedInput.Sha256)`n",
            [Text.UTF8Encoding]::new($false))
    }
    Write-Output $snapshotRecord
    $isolatedBuildExit = 0
    try {
        & $powershell -NoProfile -ExecutionPolicy Bypass -File $PSCommandPath `
            -Environment $Environment -LogPath $LogPath -CotaImageCounter $CotaImageCounter `
            -CotaFirstProvision:$CotaFirstProvision.IsPresent `
            -CotaNvsPreserve:$CotaNvsPreserve.IsPresent `
            -CotaStorageWitness:$CotaStorageWitness.IsPresent `
            -CotaStorageSnapshot:$CotaStorageSnapshot.IsPresent -CotaSnapshotRecipient $CotaSnapshotRecipient `
            -CotaFeKeyInstall:$CotaFeKeyInstall.IsPresent -CotaFeInstallRecipient $CotaFeInstallRecipient `
            -CotaFeInstallBinding $CotaFeInstallBinding `
            -CotaNativeSecurity:$CotaNativeSecurity.IsPresent `
            -CotaNativeBootloaderOnly:$CotaNativeBootloaderOnly.IsPresent `
            -UsbBoardOnly:$UsbBoardOnly.IsPresent `
            -PairCommissionPublicConfig $snapshotPairPublic `
            -CotaRemoteRelayUrl $CotaRemoteRelayUrl -CotaRemoteRelayNonce $CotaRemoteRelayNonce `
            -IsolatedProjectRoot $snapshot.ProjectRoot `
            -ExpectedSourceCommit $snapshot.Commit -ExpectedSourceArchiveSha256 $snapshot.ArchiveSha256
        $isolatedBuildExit = $LASTEXITCODE
    }
    finally {
        if ($null -ne $pairPublic -and
            ((Get-FileHash $pairPublicPath -Algorithm SHA256).Hash.ToLowerInvariant() -cne $pairPublicSha256 -or
             (Get-FileHash $snapshotPairPublic -Algorithm SHA256).Hash.ToLowerInvariant() -cne $pairPublicSha256)) {
            throw 'Clean build changed its bound public pair input.'
        }
        $parentHeadAfter = (& git -C $repositoryRoot rev-parse HEAD 2>&1 | Out-String).Trim()
        $parentStatusAfter = @(& git -C $repositoryRoot status --porcelain=v1 --untracked-files=all 2>&1)
        $repositoryKconfigHashAfter = (Get-FileHash -LiteralPath $repositoryKconfig -Algorithm SHA256).Hash
        $repositoryDependenciesHashAfter = (Get-FileHash -LiteralPath $repositoryDependenciesLock -Algorithm SHA256).Hash
        if ($LASTEXITCODE -ne 0 -or $parentHeadAfter -ne $snapshot.Commit -or $parentStatusAfter.Count -gt 0 -or
            $repositoryKconfigHashAfter -ne $repositoryKconfigHash -or
            $repositoryDependenciesHashAfter -ne $repositoryDependenciesHash) {
            throw 'The isolated release build changed the original S3 source tree, Kconfig input, or dependency lock.'
        }
        foreach ($sharedInput in $snapshot.SharedInputs) {
            if ((Get-FileHash -LiteralPath $sharedInput.Source -Algorithm SHA256).Hash.ToLowerInvariant() -ne $sharedInput.Sha256 -or
                (Get-FileHash -LiteralPath $sharedInput.StagedPath -Algorithm SHA256).Hash.ToLowerInvariant() -ne $sharedInput.Sha256) {
                throw "The isolated release build changed a shared input: $($sharedInput.RelativePath)"
            }
        }
        Write-Output 'COTA_RELEASE_ORIGINAL_SOURCE_UNCHANGED=true'
        [IO.File]::AppendAllText($LogPath, "COTA_RELEASE_ORIGINAL_SOURCE_UNCHANGED=true`n", [Text.UTF8Encoding]::new($false))
    }
    if ($isolatedBuildExit -ne 0) { exit $isolatedBuildExit }
    exit 0
}

if (-not [string]::IsNullOrWhiteSpace($Environment)) {
    if ($Environment -notmatch '^[A-Za-z0-9._-]+$') {
        throw "Invalid PlatformIO environment name '$Environment'."
    }

    $pio = (& (Join-Path $environmentRoot 'tools\Resolve-EmbeddedTool.ps1') -Name PlatformIO).Trim()
    if ([string]::IsNullOrWhiteSpace($pio) -or -not (Test-Path -LiteralPath $pio -PathType Leaf)) {
        throw "PlatformIO tool could not be resolved for environment '$Environment'."
    }

    $python = Join-Path (Split-Path -Parent $pio) 'python.exe'
    $boardManagerComponent = Join-Path $targetRoot 'managed_components\espressif__esp_board_manager'
    $boardManagerGenerator = Join-Path $boardManagerComponent 'gen_bmgr_config_codes.py'
    $boardManagerGenerationHelper = Join-Path $buildToolsRoot 'Invoke-IsolatedBoardManagerGeneration.ps1'
    $boardManagerDefaults = Join-Path $targetRoot 'components\gen_bmgr_codes\board_manager.defaults'
    $projectConfig = @(& $pio project config --json-output -d $targetRoot 2>&1)
    if ($LASTEXITCODE -ne 0) {
        throw "PlatformIO could not resolve the sdkconfig for environment '$Environment': $($projectConfig -join ' ')"
    }
    try { $configSections = @(($projectConfig -join "`n") | ConvertFrom-Json) }
    catch { throw "PlatformIO returned invalid project configuration for '$Environment'." }
    $environmentSection = @($configSections | Where-Object { $_.Count -ge 2 -and $_[0] -eq "env:$Environment" } | Select-Object -First 1)
    if ($environmentSection.Count -ne 1) { throw "PlatformIO did not resolve environment '$Environment'." }
    $sdkconfigEntry = @($environmentSection[0][1] | Where-Object { $_.Count -ge 2 -and $_[0] -eq 'board_build.esp-idf.sdkconfig_path' } | Select-Object -First 1)
    if ($sdkconfigEntry.Count -ne 1 -or [string]::IsNullOrWhiteSpace([string]$sdkconfigEntry[0][1])) {
        throw "PlatformIO environment '$Environment' does not declare board_build.esp-idf.sdkconfig_path."
    }
    $activeSdkconfig = Resolve-S3SdkconfigPath -ProjectRoot $targetRoot -ConfigPath ([string]$sdkconfigEntry[0][1])

    $releaseSdkconfig = [IO.Path]::GetFullPath((Join-Path $targetRoot '.pio\config\sdkconfig.cota-release'))
    if ([string]::Equals($activeSdkconfig, $releaseSdkconfig, [StringComparison]::OrdinalIgnoreCase)) {
        $prepareReleaseConfig = Join-Path $repositoryRoot 'tools\Prepare-CotaReleaseSdkconfig.ps1'
        & $prepareReleaseConfig -SourceConfig (Join-Path $targetRoot 'sdkconfig.telesky-esp32-s3') `
            -Overlay (Join-Path $targetRoot 'sdkconfig.cota-release.defaults') -Output $activeSdkconfig `
            -CotaImageCounter $CotaImageCounter -ProjectRoot $targetRoot `
            -CotaFirstProvision:$CotaFirstProvision.IsPresent `
            -CotaNvsPreserve:$CotaNvsPreserve.IsPresent `
            -CotaStorageWitness:$CotaStorageWitness.IsPresent `
            -CotaStorageSnapshot:$CotaStorageSnapshot.IsPresent -CotaSnapshotRecipient $CotaSnapshotRecipient `
            -CotaFeKeyInstall:$CotaFeKeyInstall.IsPresent -CotaFeInstallRecipient $CotaFeInstallRecipient `
            -CotaFeInstallBinding $CotaFeInstallBinding `
            -CotaNativeSecurity:$CotaNativeSecurity.IsPresent -UsbBoardOnly:$UsbBoardOnly.IsPresent `
            -PairCommissionPublicConfig $pairPublicPath `
            -CotaRemoteRelayUrl $CotaRemoteRelayUrl -CotaRemoteRelayNonce $CotaRemoteRelayNonce
        if ($LASTEXITCODE -ne 0) { throw 'COTA release sdkconfig preparation failed.' }
    }
    foreach ($requiredPath in @($python, $boardManagerGenerator, $boardManagerGenerationHelper, $activeSdkconfig)) {
        if (-not (Test-Path -LiteralPath $requiredPath -PathType Leaf)) {
            throw "Required S3 Board Manager build input was not found: $requiredPath"
        }
    }

    $generation = & $boardManagerGenerationHelper -Python $python -ProjectRoot $targetRoot `
        -ComponentRoot $boardManagerComponent -Board 'telesky_esp32_s3_coreboard_v1_4' `
        -CustomerPath 'boards' -LogPath $LogPath
    if ($generation.ExitCode -ne 0) { exit $generation.ExitCode }
    if (-not (Test-Path -LiteralPath $boardManagerDefaults -PathType Leaf)) {
        throw "Official Board Manager generation did not produce: $boardManagerDefaults"
    }
    $protectedKconfig = Join-Path $boardManagerComponent 'gen_codes\Kconfig.in'

    $activeConfigLines = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
    foreach ($line in Get-Content -LiteralPath $activeSdkconfig) {
        [void]$activeConfigLines.Add($line.Trim())
    }
    $missingBoardDefaults = @(
        Get-Content -LiteralPath $boardManagerDefaults |
            ForEach-Object { $_.Trim() } |
            Where-Object { $_ -match '^CONFIG_[A-Z0-9_]+=' -and -not $activeConfigLines.Contains($_) }
    )
    if ($missingBoardDefaults.Count -gt 0) {
        throw "Active PlatformIO sdkconfig is inconsistent with official Board Manager defaults: $($missingBoardDefaults -join ', ')"
    }

    $pioBuildRoot = [IO.Path]::GetFullPath((Join-Path $targetRoot ".pio\build\$Environment"))
    $isIsolatedSourceBuild = -not [string]::IsNullOrWhiteSpace($IsolatedProjectRoot)
    $isStagedSourceBuild = $isIsolatedSourceBuild -or
        -not [string]::IsNullOrWhiteSpace($DevelopmentProjectRoot)
    function Write-DependencyKconfigSeed([string]$SourceConfig, [string]$Destination) {
        # Component Manager interface v4 otherwise ignores sdkconfig on its
        # first pass. Both profiles need their actual input, without changing
        # it; official Kconfig still regenerates all build configuration outputs.
        $dependencyConfig = [ordered]@{}
        foreach ($line in [IO.File]::ReadAllLines($SourceConfig)) {
            if ($line -match '^CONFIG_([A-Z0-9_]+)=(.*)$') {
                $name = $Matches[1]
                $value = $Matches[2]
                if ($value -eq 'y') { $dependencyConfig[$name] = $true }
                elseif ($value -eq 'n') { $dependencyConfig[$name] = $false }
                elseif ($value.StartsWith('"')) { $dependencyConfig[$name] = ConvertFrom-Json $value }
                elseif ($value -match '^0x[0-9a-fA-F]+$') { $dependencyConfig[$name] = [Convert]::ToInt64($value.Substring(2), 16) }
                elseif ($value -match '^-?[0-9]+$') { $dependencyConfig[$name] = [long]::Parse($value, [Globalization.CultureInfo]::InvariantCulture) }
                else { throw "Unsupported dependency Kconfig value: $name" }
            }
            elseif ($line -match '^# CONFIG_([A-Z0-9_]+) is not set$') {
                $dependencyConfig[$Matches[1]] = $false
            }
        }
        New-Item -ItemType Directory -Force -Path (Split-Path -Parent $Destination) | Out-Null
        [IO.File]::WriteAllText($Destination,
            ($dependencyConfig | ConvertTo-Json -Depth 3), [Text.UTF8Encoding]::new($false))
    }
    # PlatformIO may clear the build directory before starting CMake. Keep
    # the typed seed outside that directory and copy it at CMake entry instead.
    Write-DependencyKconfigSeed -SourceConfig $activeSdkconfig -Destination $env:COMPANION_S3_DEPENDENCY_SDKCONFIG
    $dependencySeedRecord = 'COTA_DEPENDENCY_CONFIG=' + $env:COMPANION_S3_DEPENDENCY_SDKCONFIG +
        ';input-sha256=' + (Get-FileHash -LiteralPath $activeSdkconfig -Algorithm SHA256).Hash.ToLowerInvariant() +
        ';seed-sha256=' + (Get-FileHash -LiteralPath $env:COMPANION_S3_DEPENDENCY_SDKCONFIG -Algorithm SHA256).Hash.ToLowerInvariant()
    Write-Output $dependencySeedRecord
    [IO.File]::AppendAllText($LogPath, $dependencySeedRecord + "`n", [Text.UTF8Encoding]::new($false))
    $sdkconfigInputs = @(
        $activeSdkconfig,
        (Join-Path $pioBuildRoot 'config\sdkconfig.h')
    ) | Where-Object { Test-Path -LiteralPath $_ -PathType Leaf } | ForEach-Object { Get-Item -LiteralPath $_ }

    if ($sdkconfigInputs.Count -gt 0) {
        $latestSdkconfigWrite = ($sdkconfigInputs | Sort-Object LastWriteTimeUtc -Descending | Select-Object -First 1).LastWriteTimeUtc
        $sdkconfigHeader = Join-Path $pioBuildRoot 'config\sdkconfig.h'
        $externalBssExpected = (Test-Path -LiteralPath $sdkconfigHeader -PathType Leaf) -and
            [bool](Select-String -LiteralPath $sdkconfigHeader -Quiet -Pattern '^#define CONFIG_SPIRAM_ALLOW_BSS_SEG_EXTERNAL_MEMORY 1$')

        foreach ($linkerName in @('memory.ld', 'sections.ld')) {
            $preprocessed = Join-Path $pioBuildRoot "esp-idf\esp_system\ld\$linkerName.in"
            if (-not (Test-Path -LiteralPath $preprocessed -PathType Leaf)) { continue }

            $preprocessedItem = Get-Item -LiteralPath $preprocessed
            $semanticMismatch = $false
            if ($linkerName -eq 'sections.ld') {
                $externalBssGenerated = [bool](Select-String -LiteralPath $preprocessed -Quiet -Pattern '_ext_ram_bss_start')
                $semanticMismatch = $externalBssExpected -ne $externalBssGenerated
            }

            if ($preprocessedItem.LastWriteTimeUtc -ge $latestSdkconfigWrite -and -not $semanticMismatch) { continue }

            # PlatformIO's SCons linker preprocessor omits sdkconfig from this target's dependencies.
            foreach ($generatedPath in @(
                $preprocessed,
                (Join-Path $pioBuildRoot "esp-idf\esp_system\ld\$linkerName"),
                (Join-Path $pioBuildRoot $linkerName)
            )) {
                $resolvedPath = [IO.Path]::GetFullPath($generatedPath)
                if (-not $resolvedPath.StartsWith($pioBuildRoot + [IO.Path]::DirectorySeparatorChar, [StringComparison]::OrdinalIgnoreCase)) {
                    throw "Refusing to invalidate linker output outside '$pioBuildRoot': $resolvedPath"
                }
                if (Test-Path -LiteralPath $resolvedPath -PathType Leaf) {
                    Remove-Item -LiteralPath $resolvedPath -Force
                }
            }
            Write-Host "Invalidated stale ESP-IDF $linkerName outputs for PlatformIO environment '$Environment'."
        }
    }

    $protectedBuildStream = $null
    try {
        if (-not $isStagedSourceBuild) {
            $protectedBuildStream = [IO.File]::Open(
                $protectedKconfig,
                [IO.FileMode]::Open,
                [IO.FileAccess]::Read,
                [IO.FileShare]::Read
            )
        }
        elseif ($isIsolatedSourceBuild) {
            Write-Output 'COTA_RELEASE_COMPONENT_MANAGER_NETWORK=loopback-only'
            Write-Output 'COTA_RELEASE_DEPENDENCY_CONFIG=release-first-pass'
        }
        else {
            Write-Output 'S3_DEVELOPMENT_COMPONENT_MANAGER_TARGET=isolated-copy'
        }
        Push-Location $targetRoot
        try {
            $pioArguments = @('run', '-e', $Environment)
            if ($CotaNativeBootloaderOnly) { $pioArguments += @('--target', 'bootloader') }
            & $pio @pioArguments 2>&1 | Tee-Object -FilePath $LogPath -Append
            $pioExit = $LASTEXITCODE
        }
        finally { Pop-Location }
    }
    finally {
        if ($null -ne $protectedBuildStream) { $protectedBuildStream.Dispose() }
    }
    $protectedKconfigHashAfterBuild = (Get-FileHash -LiteralPath $protectedKconfig -Algorithm SHA256).Hash
    if (-not $isStagedSourceBuild -and $protectedKconfigHashAfterBuild -ne $generation.ProtectedKconfigSha256) {
        throw 'The S3 release build changed the protected Board Manager Kconfig.in input.'
    }
    if ($pioExit -ne 0) { exit $pioExit }
    if ($CotaNativeBootloaderOnly) {
        Invoke-NativeBuildInspection -BootloaderOnly
        exit 0
    }

    $cmakeCache = Join-Path $pioBuildRoot 'CMakeCache.txt'
    if (-not (Test-Path -LiteralPath $cmakeCache -PathType Leaf)) {
        throw "PlatformIO did not generate the ESP-IDF CMake cache: $cmakeCache"
    }
    $cmakeCommandLine = Select-String -LiteralPath $cmakeCache -Pattern '^CMAKE_COMMAND:[^=]+=' |
        Select-Object -First 1 -ExpandProperty Line
    if ([string]::IsNullOrWhiteSpace($cmakeCommandLine)) {
        throw "PlatformIO CMake cache does not declare CMAKE_COMMAND: $cmakeCache"
    }
    $cmake = $cmakeCommandLine.Substring($cmakeCommandLine.IndexOf('=') + 1)
    if (-not (Test-Path -LiteralPath $cmake -PathType Leaf)) {
        throw "PlatformIO CMake command was not found: $cmake"
    }

    $idfPythonLine = Select-String -LiteralPath $cmakeCache -Pattern '^PYTHON:[^=]+=' |
        Select-Object -First 1 -ExpandProperty Line
    if ([string]::IsNullOrWhiteSpace($idfPythonLine)) {
        throw "PlatformIO CMake cache does not declare the ESP-IDF Python command: $cmakeCache"
    }
    $idfPython = $idfPythonLine.Substring($idfPythonLine.IndexOf('=') + 1)
    if (-not (Test-Path -LiteralPath $idfPython -PathType Leaf)) {
        throw "PlatformIO ESP-IDF Python command was not found: $idfPython"
    }

    $buildEnvironmentPath = Join-Path $pioBuildRoot 'config.env'
    if (-not (Test-Path -LiteralPath $buildEnvironmentPath -PathType Leaf)) {
        throw "PlatformIO ESP-IDF build environment was not found: $buildEnvironmentPath"
    }
    $buildEnvironment = Get-Content -Raw -LiteralPath $buildEnvironmentPath | ConvertFrom-Json
    $idfPath = [string]$buildEnvironment.IDF_PATH
    if ([string]::IsNullOrWhiteSpace($idfPath) -or
        -not (Test-Path -LiteralPath (Join-Path $idfPath 'tools\cmake\project.cmake') -PathType Leaf)) {
        throw "PlatformIO ESP-IDF build environment has an invalid IDF_PATH: $idfPath"
    }

    $requirementsFile = Join-Path $buildToolsRoot 'requirements-build.txt'
    if (-not (Test-Path -LiteralPath $requirementsFile -PathType Leaf)) {
        throw "S3 build requirements were not found: $requirementsFile"
    }
    $requirementsHash = (Get-FileHash -LiteralPath $requirementsFile -Algorithm SHA256).Hash.ToLowerInvariant()
    $pythonDependenciesRoot = Join-Path $pioBuildRoot "python-build-dependencies\$requirementsHash"
    $dependencyStamp = Join-Path $pythonDependenciesRoot '.complete'
    if (-not (Test-Path -LiteralPath $dependencyStamp -PathType Leaf)) {
        New-Item -ItemType Directory -Force -Path $pythonDependenciesRoot | Out-Null
        [string[]]$pipNetworkMode = if ($isIsolatedSourceBuild) { @('--no-index') } else { @() }
        if ($isIsolatedSourceBuild) {
            $wheelhouse = Join-Path $repositoryRoot '.pio\cota-python-wheels'
            if (-not (Test-Path -LiteralPath $wheelhouse -PathType Container)) {
                throw "Offline release Python wheel cache was not found: $wheelhouse"
            }
            $pipNetworkMode += @('--find-links', $wheelhouse)
            foreach ($wheel in Get-ChildItem -LiteralPath $wheelhouse -File -Filter '*.whl' | Sort-Object Name) {
                $wheelHash = (Get-FileHash -LiteralPath $wheel.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
                $wheelRecord = "COTA_RELEASE_PYTHON_WHEEL=$($wheel.Name);sha256=$wheelHash"
                Write-Output $wheelRecord
                [IO.File]::AppendAllText($LogPath, $wheelRecord + "`n", [Text.UTF8Encoding]::new($false))
            }
            Write-Output 'COTA_RELEASE_PIP_NETWORK=disabled'
        }
        & $idfPython -m pip install @pipNetworkMode --disable-pip-version-check --no-warn-script-location `
            --target $pythonDependenciesRoot --requirement $requirementsFile 2>&1 |
            Tee-Object -FilePath $LogPath -Append
        $pipExit = $LASTEXITCODE
        if ($pipExit -ne 0) { exit $pipExit }
        [IO.File]::WriteAllText($dependencyStamp, $requirementsHash, [Text.UTF8Encoding]::new($false))
    }

    $previousIdfPath = $env:IDF_PATH
    $previousPythonPath = $env:PYTHONPATH
    try {
        $env:IDF_PATH = $idfPath
        $env:PYTHONPATH = if ([string]::IsNullOrWhiteSpace($previousPythonPath)) {
            $pythonDependenciesRoot
        }
        else {
            $pythonDependenciesRoot + [IO.Path]::PathSeparator + $previousPythonPath
        }
        & $cmake --build $pioBuildRoot --target fatfs_system_bin fatfs_storage_bin 2>&1 |
            Tee-Object -FilePath $LogPath -Append
        $fatfsExit = $LASTEXITCODE
    }
    finally {
        $env:IDF_PATH = $previousIdfPath
        $env:PYTHONPATH = $previousPythonPath
    }
    if ($fatfsExit -ne 0) { exit $fatfsExit }

    $buildGraph = Join-Path $pioBuildRoot 'build.ninja'
    $firmwareBin = Join-Path $pioBuildRoot 'firmware.bin'
    $firmwareElf = Join-Path $pioBuildRoot 'firmware.elf'
    foreach ($requiredOutput in @($buildGraph, $firmwareElf, $firmwareBin)) {
        if (-not (Test-Path -LiteralPath $requiredOutput -PathType Leaf)) {
            throw "S3 build output was not found: $requiredOutput"
        }
    }
    if ((Get-Item -LiteralPath $firmwareElf).LastWriteTimeUtc -lt
        (Get-Item -LiteralPath $buildGraph).LastWriteTimeUtc) {
        Write-Host "ESP-IDF build graph changed during filesystem generation; rebuilding firmware."
        Push-Location $targetRoot
        try {
            & $pio run -e $Environment 2>&1 | Tee-Object -FilePath $LogPath -Append
            $pioExit = $LASTEXITCODE
        }
        finally { Pop-Location }
        if ($pioExit -ne 0) { exit $pioExit }
    }
    if ((Get-Item -LiteralPath $firmwareElf).LastWriteTimeUtc -lt
        (Get-Item -LiteralPath $buildGraph).LastWriteTimeUtc) {
        throw "S3 firmware is older than the final ESP-IDF build graph: $firmwareElf"
    }
    if ((Get-Item -LiteralPath $firmwareBin).LastWriteTimeUtc -lt
        (Get-Item -LiteralPath $firmwareElf).LastWriteTimeUtc) {
        throw "S3 firmware binary is older than the final ELF: $firmwareBin"
    }

    $partitionTable = Join-Path $targetRoot 'partitions.csv'
    $partitionRows = @(
        Get-Content -LiteralPath $partitionTable |
            Where-Object { $_.Trim() -and -not $_.TrimStart().StartsWith('#') } |
            ConvertFrom-Csv -Header Name, Type, SubType, Offset, Size, Flags
    )
    $requiredLayout = [ordered]@{
        nvs       = @{ Type = 'data'; SubType = 'nvs'; Offset = '0x9000'; Size = '0x4000' }
        otadata   = @{ Type = 'data'; SubType = 'ota'; Offset = '0xd000'; Size = '0x2000' }
        phy_init  = @{ Type = 'data'; SubType = 'phy'; Offset = '0xf000'; Size = '0x1000' }
        model     = @{ Type = 'data'; SubType = 'spiffs'; Offset = '0x10000'; Size = '0x400000' }
        ota_0     = @{ Type = 'app'; SubType = 'ota_0'; Offset = '0x410000'; Size = '0x500000' }
        ota_1     = @{ Type = 'app'; SubType = 'ota_1'; Offset = '0x910000'; Size = '0x500000' }
        system    = @{ Type = 'data'; SubType = 'fat'; Offset = '0xE10000'; Size = '0xE6000' }
        storage   = @{ Type = 'data'; SubType = 'fat'; Offset = '0xEF6000'; Size = '0x109000' }
        nvs_keys  = @{ Type = 'data'; SubType = 'nvs_keys'; Offset = '0xFFF000'; Size = '0x1000' }
    }
    $previousEnd = 0L
    foreach ($name in $requiredLayout.Keys) {
        $row = @($partitionRows | Where-Object { $_.Name.Trim() -eq $name })
        if ($row.Count -ne 1 -or $row[0].Type.Trim() -ne $requiredLayout[$name].Type -or
            $row[0].SubType.Trim() -ne $requiredLayout[$name].SubType -or
            $row[0].Offset.Trim() -ne $requiredLayout[$name].Offset -or
            $row[0].Size.Trim() -ne $requiredLayout[$name].Size) {
            throw "S3 ESP-Claw partition contract mismatch for '$name'."
        }
        $offset = [Convert]::ToInt64($requiredLayout[$name].Offset.Substring(2), 16)
        $size = [Convert]::ToInt64($requiredLayout[$name].Size.Substring(2), 16)
        if ($offset -lt $previousEnd -or $offset + $size -gt 0x1000000L) {
            throw "S3 ESP-Claw partition boundary mismatch for '$name'."
        }
        $previousEnd = $offset + $size
    }
    if ($partitionRows.Count -ne $requiredLayout.Count -or $previousEnd -ne 0x1000000L) {
        throw "S3 ESP-Claw partition table must contain the exact reviewed 16 MiB layout."
    }
    foreach ($imageName in @('system', 'storage')) {
        $imagePath = Join-Path $pioBuildRoot "$imageName.bin"
        if (-not (Test-Path -LiteralPath $imagePath -PathType Leaf)) {
            throw "Official ESP-Claw filesystem image was not built: $imagePath"
        }
        $expectedSize = [Convert]::ToInt64($requiredLayout[$imageName].Size.Substring(2), 16)
        $actualSize = (Get-Item -LiteralPath $imagePath).Length
        if ($actualSize -ne $expectedSize) {
            throw "Official ESP-Claw $imageName image size mismatch: expected=$expectedSize actual=$actualSize"
        }
        Write-Output "ESP-Claw filesystem image verified: $imageName bytes=$actualSize"
    }
    if ($CotaNativeSecurity) {
        Invoke-NativeBuildInspection
    }
    if ($CotaNvsPreserve) {
        $preserveChecker = Join-Path $buildToolsRoot 'Test-CotaNvsPreserve.ps1'
        & $preserveChecker -ProjectRoot $targetRoot -BuildRoot $pioBuildRoot `
            -ExpectedSourceCommit $ExpectedSourceCommit -CotaImageCounter $CotaImageCounter `
            -CotaStorageWitness:$CotaStorageWitness.IsPresent `
            -CotaStorageSnapshot:$CotaStorageSnapshot.IsPresent -CotaSnapshotRecipient $CotaSnapshotRecipient `
            -CotaFeKeyInstall:$CotaFeKeyInstall.IsPresent -CotaFeInstallRecipient $CotaFeInstallRecipient `
            -CotaFeInstallBinding $CotaFeInstallBinding `
            -ReportPath (Join-Path (Split-Path -Parent $LogPath) 'nvs-preserve-build.json') `
            2>&1 | Tee-Object -FilePath $LogPath -Append
    }
    exit 0
}

$output = & $powershell -NoProfile -ExecutionPolicy Bypass -File $runner -ProjectRoot $targetRoot 2>&1
$code = $LASTEXITCODE
$output | Tee-Object -FilePath $LogPath
exit $code
}
finally {
    $env:IDF_COMPONENT_REGISTRY_URL = $previousRegistryUrl
    $env:IDF_COMPONENT_STORAGE_URL = $previousStorageUrl
    $env:IDF_BUILD_V2 = $previousIdfBuildV2
    $env:COMPANION_S3_SHARED_SOURCE_ROOT = $previousSharedSourceRoot
    $env:COMPANION_S3_DEPENDENCY_SDKCONFIG = $previousDependencyConfig
    $env:COMPANION_S3_RELEASE_VERSION = $previousReleaseVersion
    $env:COMPANION_S3_RELEASE_COMMIT = $previousReleaseCommit
    $env:COMPANION_S3_RELEASE_COUNTER = $previousReleaseCounter
    if ($null -ne $lease) { Exit-WorkspaceLease -Lease $lease }
}
