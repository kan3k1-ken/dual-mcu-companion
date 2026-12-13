$ErrorActionPreference = 'Stop'
$targetRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$integrationRoot = [IO.Path]::GetFullPath((Join-Path $targetRoot '..'))
$baseConfig = Join-Path $targetRoot 'sdkconfig.telesky-esp32-s3'
$overlay = Join-Path $targetRoot 'sdkconfig.cota-release.defaults'
$outputConfig = Join-Path $targetRoot ('.pio\config\sdkconfig.cota-release-contract-' + [Guid]::NewGuid().ToString('N'))

$environmentRoot = (& (Join-Path $integrationRoot 'tools\Resolve-EmbeddedEnvironment.ps1')).Trim()
$pioResolver = Join-Path $environmentRoot 'tools\Resolve-EmbeddedTool.ps1'
$pio = (& $pioResolver -Name PlatformIO).Trim()
if ([string]::IsNullOrWhiteSpace($pio) -or -not (Test-Path -LiteralPath $pio -PathType Leaf)) {
    throw 'PlatformIO could not be resolved for the S3 release-profile contract.'
}
$python = Join-Path (Split-Path -Parent $pio) 'python.exe'
if (-not (Test-Path -LiteralPath $python -PathType Leaf)) {
    throw 'PlatformIO Python could not be resolved for the isolated Board Manager contract.'
}
$buildScript = [IO.File]::ReadAllText((Join-Path $PSScriptRoot 'Invoke-Build.ps1'))
if (-not $buildScript.Contains('Invoke-IsolatedBoardManagerGeneration.ps1') -or
    -not $buildScript.Contains('$generation.ExitCode') -or
    -not $buildScript.Contains('$generation.ProtectedKconfigSha256') -or
    -not $buildScript.Contains('$protectedBuildStream = [IO.File]::Open') -or
    -not $buildScript.Contains('New-IsolatedBuildSource.ps1') -or
    -not $buildScript.Contains('-IsolatedProjectRoot $snapshot.ProjectRoot') -or
    -not $buildScript.Contains('-CotaImageCounter $CotaImageCounter') -or
    -not $buildScript.Contains('COTA_RELEASE_IMAGE_COUNTER=$CotaImageCounter') -or
    -not $buildScript.Contains('COTA_RELEASE_BUILD_TOOL_SHA256=$buildToolHash') -or
    -not $buildScript.Contains('COTA_RELEASE_SDKCONFIG_TOOL_SHA256=$sdkconfigToolHash') -or
    -not $buildScript.Contains('$buildToolsRoot = Join-Path $targetRoot ''tools''') -or
    -not $buildScript.Contains('Join-Path $repositoryRoot ''tools\Prepare-CotaReleaseSdkconfig.ps1''') -or
    -not $buildScript.Contains('-CotaImageCounter $CotaImageCounter -ProjectRoot $targetRoot') -or
    -not $buildScript.Contains('$env:IDF_COMPONENT_REGISTRY_URL = ''http://127.0.0.1:9''') -or
    -not $buildScript.Contains('$env:IDF_COMPONENT_STORAGE_URL = ''http://127.0.0.1:9''') -or
    -not $buildScript.Contains('$env:IDF_BUILD_V2 = ''y''') -or
    -not $buildScript.Contains('COTA_RELEASE_DEPENDENCY_CONFIG=release-first-pass') -or
    -not $buildScript.Contains('$env:COMPANION_S3_SHARED_SOURCE_ROOT = Join-Path $targetRoot ''.companion-shared''') -or
    -not $buildScript.Contains('$env:IDF_BUILD_V2 = $previousIdfBuildV2') -or
    -not $buildScript.Contains('COTA_RELEASE_SHARED_INPUT=') -or
    -not $buildScript.Contains('$env:COMPANION_S3_DEPENDENCY_SDKCONFIG = $previousDependencyConfig') -or
    -not $buildScript.Contains('[string[]]$pipNetworkMode = if ($isIsolatedSourceBuild)') -or
    -not $buildScript.Contains("@('--no-index')") -or
    -not $buildScript.Contains('$pipNetworkMode += @(''--find-links'', $wheelhouse)') -or
    -not $buildScript.Contains('COTA_RELEASE_ORIGINAL_SOURCE_UNCHANGED=true')) {
    throw 'The S3 build entrypoint must isolate release source/dependency writes and protect Kconfig.in throughout target compilation.'
}
$bindingTokens = $null
$bindingParseErrors = $null
$bindingAst = [Management.Automation.Language.Parser]::ParseInput($buildScript, [ref]$bindingTokens, [ref]$bindingParseErrors)
if ($bindingParseErrors.Count -gt 0) { throw 'The S3 build script could not be parsed for native pip argument verification.' }
$counterSelectorDefinitions = @($bindingAst.FindAll({
    param($node)
    $node -is [Management.Automation.Language.FunctionDefinitionAst] -and
        $node.Name -eq 'Assert-CotaImageCounterSelection'
}, $true))
if ($counterSelectorDefinitions.Count -ne 1) {
    throw 'The S3 build script must declare one release-only image counter selector.'
}
. ([scriptblock]::Create($counterSelectorDefinitions[0].Extent.Text))
Assert-CotaImageCounterSelection -BuildEnvironment 'telesky-esp32-s3-v1-release' -Counter 2
Assert-CotaImageCounterSelection -BuildEnvironment 'telesky-esp32-s3-v1' -Counter 1
$developmentCounterRejected = $false
try { Assert-CotaImageCounterSelection -BuildEnvironment 'telesky-esp32-s3-v1' -Counter 2 }
catch { $developmentCounterRejected = $true }
if (-not $developmentCounterRejected) {
    throw 'The S3 development profile accepted a non-default COTA image counter.'
}
$bindingInitial = @($bindingAst.FindAll({
    param($node)
    $node -is [Management.Automation.Language.AssignmentStatementAst] -and
        $node.Left.Extent.Text -eq '[string[]]$pipNetworkMode'
}, $true))
$bindingAppend = @($bindingAst.FindAll({
    param($node)
    $node -is [Management.Automation.Language.AssignmentStatementAst] -and
        $node.Left.Extent.Text -eq '$pipNetworkMode' -and
        $node.Operator -eq [Management.Automation.Language.TokenKind]::PlusEquals
}, $true))
if ($bindingInitial.Count -ne 1 -or $bindingAppend.Count -ne 1) {
    throw 'Expected one typed pip flag assignment and one release wheel-cache append.'
}
$wheelhouse = Join-Path ([IO.Path]::GetTempPath()) 's3-offline-argument-fixture'
foreach ($isIsolatedSourceBuild in @($false, $true)) {
    # Execute only the actual flag assignments, never the build itself.
    . ([scriptblock]::Create($bindingInitial[0].Extent.Text))
    if ($isIsolatedSourceBuild) { . ([scriptblock]::Create($bindingAppend[0].Extent.Text)) }
    $argumentOutput = @(& $python -c 'import json, sys; print(json.dumps(sys.argv[1:]))' @pipNetworkMode 2>&1)
    if ($LASTEXITCODE -ne 0) { throw 'Native pip argument fixture failed.' }
    $actualArguments = ConvertFrom-Json -InputObject ($argumentOutput -join "`n") -NoEnumerate
    $expectedArguments = @(if ($isIsolatedSourceBuild) { '--no-index'; '--find-links'; $wheelhouse })
    if ($actualArguments.Count -ne $expectedArguments.Count) { throw 'Native pip flags were split into characters or dropped.' }
    for ($argumentIndex = 0; $argumentIndex -lt $expectedArguments.Count; $argumentIndex++) {
        if ($actualArguments[$argumentIndex] -cne $expectedArguments[$argumentIndex]) { throw 'Native pip argument ordering or value changed.' }
    }
}
Write-Output 'PASS native pip bindings: isolated development/release sources receive three intact offline arguments.'
if (-not $buildScript.Contains('if (-not [string]::IsNullOrWhiteSpace($Environment) -and [string]::IsNullOrWhiteSpace($IsolatedProjectRoot))') -or
    $buildScript.Contains('if ($Environment -eq ''telesky-esp32-s3-v1-release'' -and [string]::IsNullOrWhiteSpace($IsolatedProjectRoot))') -or
    -not $buildScript.Contains('COTA_BUILD_PROFILE=$Environment')) {
    throw 'Every public PlatformIO build must isolate dependency writes and record its actual development/release profile.'
}
$cmakeScript = [IO.File]::ReadAllText((Join-Path $targetRoot 'CMakeLists.txt'))
if (-not $cmakeScript.Contains('COMPANION_S3_DEPENDENCY_SDKCONFIG') -or
    -not $cmakeScript.Contains('sdkconfig.cota-development.dependencies.json') -or
    -not $buildScript.Contains('Write-DependencyKconfigSeed -SourceConfig $activeSdkconfig -Destination $env:COMPANION_S3_DEPENDENCY_SDKCONFIG') -or
    -not $buildScript.Contains('Join-Path $targetRoot ''.pio\config\sdkconfig.cota-development.dependencies.json''') -or
    -not $cmakeScript.Contains('configure_file("${companion_dependency_config}" "${CMAKE_BINARY_DIR}/config/sdkconfig.json" COPYONLY)')) {
    throw 'CMake must seed both profiles from their actual input after PlatformIO build-directory initialization.'
}

$fixtureRoot = Join-Path ([IO.Path]::GetTempPath()) ('s3-cota-release-contract-' + [Guid]::NewGuid().ToString('N'))
$fixtureRepo = Join-Path $fixtureRoot 'repo'
$fixtureSnapshot = Join-Path $fixtureRepo '.pio\cota-release-source-contract'
$sourceSnapshotBuilder = Join-Path $PSScriptRoot 'New-IsolatedBuildSource.ps1'
$sourceBuilderText = [IO.File]::ReadAllText($sourceSnapshotBuilder)
if (-not $sourceBuilderText.Contains('dependencies.lock') -or
    -not $sourceBuilderText.Contains('relocate only')) {
    throw 'The isolated source builder must relocate snapshot-local dependencies.lock paths.'
}
$fixtureProject = Join-Path $fixtureRoot 'project'
$fixtureComponent = Join-Path $fixtureProject 'managed_components\espressif__esp_board_manager'
$fixtureKconfig = Join-Path $fixtureComponent 'gen_codes\Kconfig.in'
$fixtureGenerator = Join-Path $fixtureComponent 'gen_bmgr_config_codes.py'
$fixtureLog = Join-Path $fixtureRoot 'generator.log'
$generationHelper = Join-Path $PSScriptRoot 'Invoke-IsolatedBoardManagerGeneration.ps1'
try {
    $seedDefinitions = @($bindingAst.FindAll({
        param($node)
        $node -is [Management.Automation.Language.FunctionDefinitionAst] -and
            $node.Name -eq 'Write-DependencyKconfigSeed'
    }, $true))
    if ($seedDefinitions.Count -ne 1) { throw 'Expected one shared typed dependency seed generator.' }
    . ([scriptblock]::Create($seedDefinitions[0].Extent.Text))
    New-Item -ItemType Directory -Force -Path $fixtureProject | Out-Null
    $seedInput = Join-Path $fixtureProject 'sdkconfig.fixture'
    [IO.File]::WriteAllText($seedInput,
        "CONFIG_BOOL=y`nCONFIG_OFF=n`n# CONFIG_UNSET is not set`nCONFIG_TEXT=`"native fixture`"`nCONFIG_HEX=0x20`nCONFIG_COUNT=42`nCONFIG_NEGATIVE=-3`nCONFIG_ZERO=0`n",
        [Text.UTF8Encoding]::new($false))
    $seedInputHash = (Get-FileHash -LiteralPath $seedInput -Algorithm SHA256).Hash
    $seedGuard = Join-Path $fixtureRoot 'seed-guard.cmake'
    $guardEnd = $cmakeScript.IndexOf('include("${CMAKE_SOURCE_DIR}/tools/cmake/esp_idf_patch.cmake")', [StringComparison]::Ordinal)
    if ($guardEnd -lt 0) { throw 'Cannot locate the actual CMake dependency-seed guard.' }
    $guardSetup = @'
file(TO_CMAKE_PATH "${COTA_SEED_FIXTURE_SOURCE}" CMAKE_SOURCE_DIR)
file(TO_CMAKE_PATH "${COTA_SEED_FIXTURE_BUILD}" CMAKE_BINARY_DIR)
'@
    [IO.File]::WriteAllText($seedGuard, $guardSetup + "`n" + $cmakeScript.Substring(0, $guardEnd), [Text.UTF8Encoding]::new($false))
    $seedCmake = (Get-Command cmake -ErrorAction Stop).Source
    $previousSeedPath = $env:COMPANION_S3_DEPENDENCY_SDKCONFIG
    try {
        foreach ($seedProfile in @('release', 'development')) {
            $seedOutput = Join-Path $fixtureProject ".pio\config\sdkconfig.cota-$seedProfile.dependencies.json"
            Write-DependencyKconfigSeed -SourceConfig $seedInput -Destination $seedOutput
            $seedValues = Get-Content -LiteralPath $seedOutput -Raw | ConvertFrom-Json
            if ($seedValues.BOOL -isnot [bool] -or -not $seedValues.BOOL -or
                $seedValues.OFF -isnot [bool] -or $seedValues.OFF -or
                $seedValues.UNSET -isnot [bool] -or $seedValues.UNSET -or
                $seedValues.TEXT -cne 'native fixture' -or $seedValues.HEX -ne 32 -or
                $seedValues.COUNT -ne 42 -or $seedValues.NEGATIVE -ne -3 -or $seedValues.ZERO -ne 0 -or
                (Get-FileHash -LiteralPath $seedInput -Algorithm SHA256).Hash -ne $seedInputHash) {
                throw 'The actual dependency seed generator lost types or changed its sdkconfig input.'
            }
            $seedBuild = Join-Path $fixtureRoot "seed-$seedProfile-build"
            $env:COMPANION_S3_DEPENDENCY_SDKCONFIG = $seedOutput
            $guardResult = @(& $seedCmake "-DCOTA_SEED_FIXTURE_SOURCE=$fixtureProject" "-DCOTA_SEED_FIXTURE_BUILD=$seedBuild" -P $seedGuard 2>&1)
            if ($LASTEXITCODE -ne 0 -or
                (Get-FileHash -LiteralPath (Join-Path $seedBuild 'config\sdkconfig.json') -Algorithm SHA256).Hash -ne
                (Get-FileHash -LiteralPath $seedOutput -Algorithm SHA256).Hash) {
                throw "The actual CMake guard did not bind the $seedProfile seed: $($guardResult -join ' ')"
            }
        }
        $env:COMPANION_S3_DEPENDENCY_SDKCONFIG = $seedInput
        $rejectedBuild = Join-Path $fixtureRoot 'seed-rejected-build'
        $rejectedSeed = @(& $seedCmake "-DCOTA_SEED_FIXTURE_SOURCE=$fixtureProject" "-DCOTA_SEED_FIXTURE_BUILD=$rejectedBuild" -P $seedGuard 2>&1)
        if ($LASTEXITCODE -eq 0 -or (Test-Path -LiteralPath (Join-Path $rejectedBuild 'config\sdkconfig.json'))) {
            throw 'CMake accepted a dependency seed outside the selected S3 profile paths.'
        }
    }
    finally { $env:COMPANION_S3_DEPENDENCY_SDKCONFIG = $previousSeedPath }
    Write-Output 'PASS dependency seed bindings: release/development preserve native Kconfig types and input bytes; actual CMake copies exact JSON and rejects other paths.'
    foreach ($sharedDirectory in @('contracts', 'third_party\slvdev_esp32_ai\runtime')) {
        $sharedFixtureDirectory = Join-Path $fixtureRoot $sharedDirectory
        New-Item -ItemType Directory -Force -Path $sharedFixtureDirectory | Out-Null
        [IO.File]::WriteAllText((Join-Path $sharedFixtureDirectory 'fixture.h'), "/* shared fixture */`n", [Text.UTF8Encoding]::new($false))
    }
    New-Item -ItemType Directory -Force -Path (Join-Path $fixtureRepo 'managed_components\fixture') | Out-Null
    [IO.File]::WriteAllText((Join-Path $fixtureRepo '.gitignore'), ".pio/`n", [Text.UTF8Encoding]::new($false))
    [IO.File]::WriteAllText((Join-Path $fixtureRepo 'platformio.ini'), "[platformio]`n", [Text.UTF8Encoding]::new($false))
    [IO.File]::WriteAllText((Join-Path $fixtureRepo 'CMakeLists.txt'), "project(fixture)`n", [Text.UTF8Encoding]::new($false))
    [IO.File]::WriteAllText((Join-Path $fixtureRepo 'dependencies.lock'), "fixture-local-path: $fixtureRepo\components\fixture`n", [Text.UTF8Encoding]::new($false))
    [IO.File]::WriteAllText((Join-Path $fixtureRepo 'managed_components\fixture\component.txt'), "fixture-component`n", [Text.UTF8Encoding]::new($false))
    & git -C $fixtureRepo init --quiet
    if ($LASTEXITCODE -ne 0) { throw 'Could not initialize isolated source fixture repository.' }
    & git -C $fixtureRepo config user.name 'COTA contract fixture'
    & git -C $fixtureRepo config user.email 'cota-contract@example.invalid'
    & git -C $fixtureRepo config core.autocrlf false
    & git -C $fixtureRepo add --all
    if ($LASTEXITCODE -ne 0) { throw 'Could not stage isolated source fixture.' }
    & git -C $fixtureRepo commit --quiet -m 'fixture source'
    if ($LASTEXITCODE -ne 0) { throw 'Could not commit isolated source fixture.' }

    $fixtureCommit = (& git -C $fixtureRepo rev-parse HEAD).Trim()
    $snapshot = & $sourceSnapshotBuilder -ProjectRoot $fixtureRepo -Destination $fixtureSnapshot
    $snapshotLock = (Get-Content -Raw -LiteralPath (Join-Path $fixtureSnapshot 'dependencies.lock')).Replace("`r`n", "`n").Replace("`r", "`n")
    $expectedSnapshotLock = "fixture-local-path: $fixtureSnapshot\components\fixture`n"
    if ($snapshot.Commit -ne $fixtureCommit -or
        $snapshotLock -ne $expectedSnapshotLock) {
        throw "The isolated S3 source snapshot did not preserve the exact fixture commit: expected=$fixtureCommit actual=$($snapshot.Commit) lock=[$snapshotLock]"
    }
    if ($snapshot.SharedRoot -ne (Join-Path $fixtureSnapshot '.companion-shared') -or
        @($snapshot.SharedInputs).Count -ne 2) {
        throw 'The source snapshot did not freeze the two declared shared input directories.'
    }
    foreach ($sharedInput in $snapshot.SharedInputs) {
        if ((Get-FileHash -LiteralPath $sharedInput.Source -Algorithm SHA256).Hash.ToLowerInvariant() -ne $sharedInput.Sha256 -or
            (Get-FileHash -LiteralPath $sharedInput.StagedPath -Algorithm SHA256).Hash.ToLowerInvariant() -ne $sharedInput.Sha256) {
            throw 'The source snapshot shared-input provenance did not match both source and staged files.'
        }
        [IO.File]::WriteAllText($sharedInput.StagedPath, 'isolated mutation', [Text.UTF8Encoding]::new($false))
        if ((Get-FileHash -LiteralPath $sharedInput.Source -Algorithm SHA256).Hash.ToLowerInvariant() -ne $sharedInput.Sha256) {
            throw 'A staged shared-input write reached its integration workspace source.'
        }
    }
    $fixtureSnapshotComponent = Join-Path $fixtureSnapshot 'managed_components\fixture\component.txt'
    [IO.File]::WriteAllText((Join-Path $fixtureSnapshot 'dependencies.lock'), "generated-lock`n", [Text.UTF8Encoding]::new($false))
    Remove-Item -LiteralPath $fixtureSnapshotComponent -Force
    $originalLock = (Get-Content -Raw -LiteralPath (Join-Path $fixtureRepo 'dependencies.lock')).Replace("`r`n", "`n").Replace("`r", "`n")
    $originalComponent = (Get-Content -Raw -LiteralPath (Join-Path $fixtureRepo 'managed_components\fixture\component.txt')).Replace("`r`n", "`n").Replace("`r", "`n")
    $expectedOriginalLock = "fixture-local-path: $fixtureRepo\components\fixture`n"
    if ($originalLock -ne $expectedOriginalLock -or $originalComponent -ne "fixture-component`n") {
        throw 'Writes in the isolated S3 source snapshot reached the original fixture repository.'
    }
    $snapshotStatus = @(& git -C $fixtureSnapshot status --porcelain=v1 --untracked-files=all)
    if ($LASTEXITCODE -ne 0 -or $snapshotStatus.Count -ne 0) {
        throw 'The isolated source snapshot lost its clean parent-commit identity under the ignored .pio path.'
    }
    $dirtyMarker = Join-Path $fixtureRepo 'uncommitted-source.txt'
    [IO.File]::WriteAllText($dirtyMarker, 'uncommitted', [Text.UTF8Encoding]::new($false))
    $dirtySnapshotRejected = $false
    try {
        & $sourceSnapshotBuilder -ProjectRoot $fixtureRepo `
            -Destination (Join-Path $fixtureRepo '.pio\cota-release-source-dirty') | Out-Null
    }
    catch {
        $dirtySnapshotRejected = $true
    }
    if (-not $dirtySnapshotRejected -or
        (Test-Path -LiteralPath (Join-Path $fixtureRepo '.pio\cota-release-source-dirty'))) {
        throw 'The isolated source builder accepted a dirty S3 worktree or left an output behind.'
    }
    Remove-Item -LiteralPath $dirtyMarker -Force

    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $fixtureKconfig) | Out-Null
    $fixtureKconfigText = "menu `"Fixture`"`nendmenu`n"
    [IO.File]::WriteAllText($fixtureKconfig, $fixtureKconfigText, [Text.UTF8Encoding]::new($false))
    $fixtureGeneratorSource = @'
from pathlib import Path
import sys

root = Path(__file__).resolve().parent
args = sys.argv[1:]
project = Path(args[args.index("--project-dir") + 1])
board = args[args.index("-b") + 1]
(root / "gen_codes" / "Kconfig.in").write_text('menu "Fixture"\nendmenu\n', encoding="utf-8")
print(f"FIXTURE_BOARD_MANAGER_GENERATED={board}")
if board == "write-protected":
    protected = project / "managed_components" / "espressif__esp_board_manager" / "gen_codes" / "Kconfig.in"
    try:
        protected.write_text("corrupted\n", encoding="utf-8")
    except PermissionError:
        sys.exit(17)
    sys.exit(0)
defaults = project / "components" / "gen_bmgr_codes" / "board_manager.defaults"
defaults.parent.mkdir(parents=True, exist_ok=True)
defaults.write_text("CONFIG_FIXTURE=y\n", encoding="utf-8")
'@
    [IO.File]::WriteAllText($fixtureGenerator, $fixtureGeneratorSource, [Text.UTF8Encoding]::new($false))

    $fixtureIdentity = "COTA_RELEASE_SOURCE_COMMIT=$fixtureCommit"
    [IO.File]::WriteAllText($fixtureLog, $fixtureIdentity + "`n", [Text.UTF8Encoding]::new($false))
    $fixtureHash = (Get-FileHash -LiteralPath $fixtureKconfig -Algorithm SHA256).Hash
    $generationResult = & $generationHelper -Python $python -ProjectRoot $fixtureProject `
        -ComponentRoot $fixtureComponent -Board 'fixture' -CustomerPath 'NONE' -LogPath $fixtureLog
    if ($generationResult.ExitCode -ne 0 -or $generationResult.ProtectedKconfigSha256 -ne $fixtureHash) {
        throw 'Isolated Board Manager generation failed or changed the repository Kconfig fixture.'
    }
    $successfulLog = [IO.File]::ReadAllText($fixtureLog)
    if (-not $successfulLog.Contains($fixtureIdentity) -or
        -not $successfulLog.Contains('FIXTURE_BOARD_MANAGER_GENERATED=fixture')) {
        throw 'Board Manager generation overwrote the release source identity or discarded generator output.'
    }
    if (Test-Path -LiteralPath $generationResult.TemporaryRoot) {
        throw 'Isolated Board Manager temporary copy was not removed after a successful generation.'
    }
    $fixtureDefaults = Join-Path $fixtureProject 'components\gen_bmgr_codes\board_manager.defaults'
    if (-not (Test-Path -LiteralPath $fixtureDefaults -PathType Leaf)) {
        throw 'Isolated Board Manager generation did not preserve project-side defaults output.'
    }

    $blockedResult = & $generationHelper -Python $python -ProjectRoot $fixtureProject `
        -ComponentRoot $fixtureComponent -Board 'write-protected' -CustomerPath 'NONE' -LogPath $fixtureLog
    if ($blockedResult.ExitCode -eq 0 -or
        (Get-FileHash -LiteralPath $fixtureKconfig -Algorithm SHA256).Hash -ne $fixtureHash) {
        throw 'The isolation guard did not reject a generator write to the repository Kconfig fixture.'
    }
    $rejectedLog = [IO.File]::ReadAllText($fixtureLog)
    if (-not $rejectedLog.Contains($fixtureIdentity) -or
        -not $rejectedLog.Contains('FIXTURE_BOARD_MANAGER_GENERATED=fixture') -or
        -not $rejectedLog.Contains('FIXTURE_BOARD_MANAGER_GENERATED=write-protected')) {
        throw 'Rejected Board Manager generation lost release identity or prior generator evidence.'
    }
    if (Test-Path -LiteralPath $blockedResult.TemporaryRoot) {
        throw 'Isolated Board Manager temporary copy was not removed after a rejected source write.'
    }
}
finally {
    if (Test-Path -LiteralPath $fixtureRoot -PathType Container) {
        $fixturePrefix = [IO.Path]::GetFullPath([IO.Path]::GetTempPath()).TrimEnd('\') + '\'
        $resolvedFixtureRoot = [IO.Path]::GetFullPath($fixtureRoot)
        if (-not $resolvedFixtureRoot.StartsWith($fixturePrefix, [StringComparison]::OrdinalIgnoreCase)) {
            throw "Refusing to remove release-profile fixture outside the system temp directory: $resolvedFixtureRoot"
        }
        Remove-Item -LiteralPath $resolvedFixtureRoot -Recurse -Force
    }
}

$sectionsJson = @(& $pio project config --json-output -d $targetRoot)
if ($LASTEXITCODE -ne 0) { throw 'PlatformIO project configuration query failed.' }
$sections = @(($sectionsJson -join "`n") | ConvertFrom-Json)

function Get-EnvironmentSdkconfig([string]$Environment) {
    $section = @($sections | Where-Object { $_.Count -ge 2 -and $_[0] -eq "env:$Environment" } | Select-Object -First 1)
    if ($section.Count -ne 1) { throw "PlatformIO environment missing: $Environment" }
    $entry = @($section[0][1] | Where-Object { $_.Count -ge 2 -and $_[0] -eq 'board_build.esp-idf.sdkconfig_path' } | Select-Object -First 1)
    if ($entry.Count -ne 1) { throw "sdkconfig path missing: $Environment" }
    return [string]$entry[0][1]
}

if ((Get-EnvironmentSdkconfig 'telesky-esp32-s3-v1') -ne 'sdkconfig.telesky-esp32-s3' -or
    (Get-EnvironmentSdkconfig 'telesky-esp32-s3-v1-release') -ne '.pio/config/sdkconfig.cota-release') {
    throw 'Development and COTA release environments must select separate sdkconfig files.'
}

$baseHash = (Get-FileHash -LiteralPath $baseConfig -Algorithm SHA256).Hash
$prepare = Join-Path $PSScriptRoot 'Prepare-CotaReleaseSdkconfig.ps1'
if (Test-Path -LiteralPath $outputConfig) {
    throw "Refusing to overwrite an existing COTA release contract fixture: $outputConfig"
}
try {
& $prepare -SourceConfig $baseConfig -Overlay $overlay -Output $outputConfig -ProjectRoot $targetRoot | Out-Null
if ($LASTEXITCODE -ne 0) { throw 'Effective COTA release sdkconfig generation failed.' }
$counterTwoOutput = @(& $prepare -SourceConfig $baseConfig -Overlay $overlay -Output $outputConfig `
    -CotaImageCounter 2 -ProjectRoot $targetRoot)
if ($LASTEXITCODE -ne 0 -or -not ($counterTwoOutput -contains 'COTA_RELEASE_IMAGE_COUNTER=2') -or
    @(Select-String -LiteralPath $outputConfig -Pattern '^CONFIG_COMPANION_COTA_IMAGE_COUNTER=2$').Count -ne 1) {
    throw 'The COTA release sdkconfig did not select explicit image counter 2.'
}
foreach ($invalidCounter in @(0, 2147483648)) {
    $invalidCounterRejected = $false
    try {
        & $prepare -SourceConfig $baseConfig -Overlay $overlay -Output $outputConfig `
            -CotaImageCounter $invalidCounter -ProjectRoot $targetRoot | Out-Null
    }
    catch { $invalidCounterRejected = $true }
    if (-not $invalidCounterRejected) { throw "The COTA release profile accepted invalid image counter $invalidCounter." }
}
& $prepare -SourceConfig $baseConfig -Overlay $overlay -Output $outputConfig -ProjectRoot $targetRoot | Out-Null
if ($LASTEXITCODE -ne 0) { throw 'The default COTA release sdkconfig could not be restored after counter tests.' }
if ((Get-FileHash -LiteralPath $baseConfig -Algorithm SHA256).Hash -ne $baseHash) {
    throw 'COTA profile test modified the development sdkconfig.'
}

function Get-SdkconfigValues([string]$Path) {
    $values = @{}
    foreach ($line in [IO.File]::ReadAllLines($Path)) {
        if ($line -match '^CONFIG_([A-Z0-9_]+)=(.*)$') { $values[$Matches[1]] = $Matches[2] }
        elseif ($line -match '^# CONFIG_([A-Z0-9_]+) is not set$') { $values[$Matches[1]] = '<unset>' }
    }
    return $values
}

$base = Get-SdkconfigValues $baseConfig
$release = Get-SdkconfigValues $outputConfig
foreach ($key in @($base.Keys + $release.Keys | Sort-Object -Unique)) {
    if ($key -in @('SECURE_BOOT', 'SECURE_BOOT_BUILD_SIGNED_BINARIES')) { continue }
    if ($key -eq 'COMPANION_COTA_FIRST_PROVISION' -and
        ($null -eq $base[$key] -or $base[$key] -eq '<unset>') -and $release[$key] -eq '<unset>') { continue }
    if ($base[$key] -ne $release[$key]) { throw "Release overlay unexpectedly changed sdkconfig option '$key'." }
}
if ($base['SECURE_BOOT'] -ne '<unset>' -or $base['FLASH_ENCRYPTION_ENABLED'] -ne '<unset>' -or
    $release['SECURE_BOOT'] -ne 'y' -or $release['SECURE_BOOT_V2_RSA_SUPPORTED'] -ne 'y' -or
    $release['SECURE_BOOT_V2_PREFERRED'] -ne 'y' -or
    $release['SECURE_BOOT_BUILD_SIGNED_BINARIES'] -ne '<unset>' -or
    $release['COMPANION_COTA_IMAGE_COUNTER'] -ne '1' -or
    $release['COMPANION_COTA_FIRST_PROVISION'] -ne '<unset>' -or
    $release['FLASH_ENCRYPTION_ENABLED'] -ne '<unset>') {
    throw 'COTA release security settings are incomplete or unsafe for external signing.'
}
if (Select-String -LiteralPath $overlay -Pattern 'PRIVATE|SIGNING_KEY' -Quiet) {
    throw 'The release sdkconfig overlay must not contain private signing material or a key path.'
}
}
finally {
    if (Test-Path -LiteralPath $outputConfig -PathType Leaf) {
        Remove-Item -LiteralPath $outputConfig -Force
    }
}
Write-Output 'S3 COTA release profile contract passed: source identity retained in the appended log, isolated Board Manager output, protected Kconfig.in, RSA Secure Boot v2 enabled, build signing disabled, development config unchanged.'
