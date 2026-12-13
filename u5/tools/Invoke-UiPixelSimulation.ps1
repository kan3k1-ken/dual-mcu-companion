[CmdletBinding()]
param(
    [ValidatePattern('^[A-Za-z0-9][A-Za-z0-9._-]{0,63}$')]
    [string]$RunId = (Get-Date).ToUniversalTime().ToString('yyyyMMddTHHmmssZ'),
    [string]$OutputRoot = 'artifacts/u5/ui',
    [switch]$AnimationRegression
)

$ErrorActionPreference = 'Stop'
$integrationRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$sourcePath = Join-Path $PSScriptRoot 'ui-pixel-simulator'
$resolvedOutputRoot = [IO.Path]::GetFullPath((Join-Path $integrationRoot $OutputRoot))
$uiEvidenceRoot = [IO.Path]::GetFullPath((Join-Path $integrationRoot 'artifacts/u5/ui'))
if (-not $resolvedOutputRoot.StartsWith($uiEvidenceRoot + [IO.Path]::DirectorySeparatorChar,
                                      [StringComparison]::OrdinalIgnoreCase) -and
    -not $resolvedOutputRoot.Equals($uiEvidenceRoot, [StringComparison]::OrdinalIgnoreCase)) {
    throw 'Pixel simulation output must remain under artifacts/u5/ui.'
}
$buildPath = Join-Path $resolvedOutputRoot 'pixel-simulator-build'
$outputPath = Join-Path $resolvedOutputRoot 'pixels'
$evidencePath = Join-Path $resolvedOutputRoot 'pixel-simulation-evidence.json'
$cmakePath = if ($env:COMPANION_CMAKE) { $env:COMPANION_CMAKE } else { (Get-Command cmake -ErrorAction Stop).Source }
$ninjaPath = if ($env:COMPANION_NINJA) { $env:COMPANION_NINJA } else { (Get-Command ninja -ErrorAction Stop).Source }
$clangPath = if ($env:COMPANION_CLANG) { $env:COMPANION_CLANG } else { (Get-Command clang -ErrorAction Stop).Source }

foreach ($path in @($sourcePath, $cmakePath, $ninjaPath, $clangPath)) {
    if (-not (Test-Path -LiteralPath $path -PathType Leaf -ErrorAction SilentlyContinue) -and
        -not (Test-Path -LiteralPath $path -PathType Container)) {
        throw "Missing UI pixel simulation prerequisite: $path"
    }
}

New-Item -ItemType Directory -Force -Path $buildPath, $outputPath | Out-Null
& $cmakePath -S $sourcePath -B $buildPath -G Ninja `
    "-DCMAKE_MAKE_PROGRAM=$ninjaPath" "-DCMAKE_C_COMPILER=$clangPath" `
    '-DLV_BUILD_EXAMPLES=OFF' '-DLV_BUILD_DEMOS=OFF' 2>&1
if ($LASTEXITCODE -ne 0) { throw "UI pixel simulator configuration failed: $buildPath" }
& $cmakePath --build $buildPath --config Debug --target lvgl_pixel_simulator 2>&1
if ($LASTEXITCODE -ne 0) { throw "UI pixel simulator build failed: $buildPath" }

$executable = Join-Path $buildPath 'lvgl_pixel_simulator.exe'
if (-not (Test-Path -LiteralPath $executable -PathType Leaf)) {
    throw "UI pixel simulator executable is missing: $executable"
}
if ($AnimationRegression) {
    & $executable $outputPath --animation-regression 2>&1
    if ($LASTEXITCODE -ne 0) { throw "Animation regression failed; retained report: $outputPath/animation-regression.json" }
}
& $executable $outputPath 2>&1
if ($LASTEXITCODE -ne 0) { throw "UI pixel simulator execution failed: $executable" }

$expected = @(
    'face-normal.bmp', 'face-happy.bmp', 'face-concerned.bmp', 'face-unknown.bmp', 'face-blink.bmp',
    'pin.bmp', 'pin-checking.bmp', 'pin-unavailable.bmp', 'pin-denied.bmp',
    'pin-locked.bmp', 'pin-owner-required.bmp', 'pin-accepted.bmp',
    'menu-status.bmp', 'menu-device.bmp', 'menu-network.bmp', 'menu-privacy.bmp',
    'menu-control.bmp', 'menu-games.bmp', 'menu-settings.bmp',
    'detail-status.bmp', 'detail-status-negative-small.bmp',
    'detail-status-negative-fraction.bmp', 'detail-status-negative-whole.bmp',
    'detail-status-negative-mixed.bmp', 'detail-status-zero.bmp',
    'detail-status-positive-small.bmp', 'detail-status-positive.bmp',
    'detail-status-minimum.bmp', 'detail-status-maximum.bmp',
    'detail-status-unknown.bmp', 'detail-status-stale.bmp', 'detail-status-recovered.bmp',
    'detail-status-after-chinese.bmp', 'detail-device.bmp', 'detail-device-stale.bmp',
    'detail-device-recovered.bmp', 'detail-device-after-chinese.bmp', 'detail-network.bmp',
    'detail-network-online.bmp', 'detail-network-offline.bmp',
    'detail-network-recovered.bmp', 'detail-network-reentered.bmp', 'detail-privacy.bmp',
    'detail-control-readonly.bmp', 'detail-settings-english.bmp',
        'detail-settings-chinese.bmp', 'detail-settings-english-toggled.bmp',
        'detail-control-authorized.bmp', 'detail-control-awaiting-pc9.bmp',
    'game-menu.bmp', 'game-snake.bmp'
)
$screenshots = foreach ($name in $expected) {
    $path = Join-Path $outputPath $name
    if (-not (Test-Path -LiteralPath $path -PathType Leaf)) { throw "Missing rendered screenshot: $path" }
    [ordered]@{
        name = $name
        sha256 = (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant()
        bytes = (Get-Item -LiteralPath $path).Length
    }
}
$evidence = [ordered]@{
    schemaVersion = 1
    lane = 'u5'
    runId = $RunId
    renderer = 'lvgl-headless-pixel'
    source = 'u5/tools/ui-pixel-simulator/lvgl_pixel_simulator.c'
    resolution = [ordered]@{ width = 320; height = 240 }
    screenshots = $screenshots
    limitations = @('Does not prove FT6336 electrical input, SPI/DMA/cache behavior, LCD panel pixels, or target timing.')
    coverage = [ordered]@{
        pages = @('face', 'pin', 'menu', 'detail', 'game-menu', 'game')
        menuItems = @('status', 'device', 'network', 'privacy', 'control', 'games', 'settings')
        detailStates = @('status', 'status-negative-small', 'status-negative-fraction',
            'status-negative-whole', 'status-negative-mixed', 'status-zero',
            'status-positive-small', 'status-positive', 'status-minimum', 'status-maximum',
            'status-unknown', 'status-stale', 'status-recovered', 'status-after-chinese',
            'device', 'device-stale', 'device-recovered', 'device-after-chinese',
            'network', 'network-online', 'network-offline', 'network-recovered',
            'network-reentered', 'privacy', 'control-readonly', 'settings-english',
            'settings-chinese', 'control-authorized', 'control-awaiting-pc9')
        gameStates = @('menu', 'snake')
        interactionStates = @('pin-entry', 'pin-checking', 'pin-unavailable', 'pin-denied', 'pin-locked', 'pin-owner-required', 'pin-accepted-readonly', 'menu-carousel', 'detail-back', 'language-toggle', 'game-select', 'game-back')
    }
}
$evidence | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath $evidencePath -Encoding utf8
Write-Output "PASS: U5 LVGL pixel simulation"
Write-Output "Evidence: $evidencePath"
