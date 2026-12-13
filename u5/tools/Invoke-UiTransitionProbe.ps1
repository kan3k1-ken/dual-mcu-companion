[CmdletBinding()]
param(
    [ValidatePattern('^[A-Za-z0-9][A-Za-z0-9._-]{0,63}$')]
    [string]$RunId = (Get-Date).ToUniversalTime().ToString('yyyyMMddTHHmmssZ')
)

$ErrorActionPreference = 'Stop'
$integrationRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$sourcePath = Join-Path $PSScriptRoot 'ui-transition-probe'
$buildPath = Join-Path $integrationRoot 'artifacts\u5\ui\transition-probe-build'
$evidencePath = Join-Path $integrationRoot 'artifacts\u5\ui\transition-probe-evidence.json'
$cmakePath = if ($env:COMPANION_CMAKE) { $env:COMPANION_CMAKE } else { (Get-Command cmake -ErrorAction Stop).Source }
$ninjaPath = if ($env:COMPANION_NINJA) { $env:COMPANION_NINJA } else { (Get-Command ninja -ErrorAction Stop).Source }
$clangPath = if ($env:COMPANION_CLANG) { $env:COMPANION_CLANG } else { (Get-Command clang -ErrorAction Stop).Source }

foreach ($path in @($sourcePath, $cmakePath, $ninjaPath, $clangPath)) {
    if (-not (Test-Path -LiteralPath $path -PathType Leaf -ErrorAction SilentlyContinue) -and
        -not (Test-Path -LiteralPath $path -PathType Container)) {
        throw "Missing UI transition probe prerequisite: $path"
    }
}

New-Item -ItemType Directory -Force -Path (Split-Path -Parent $buildPath) | Out-Null
& $cmakePath -S $sourcePath -B $buildPath -G Ninja `
    "-DCMAKE_MAKE_PROGRAM=$ninjaPath" "-DCMAKE_C_COMPILER=$clangPath" `
    '-DLV_BUILD_EXAMPLES=OFF' '-DLV_BUILD_DEMOS=OFF' 2>&1
if ($LASTEXITCODE -ne 0) { throw "UI transition probe configuration failed: $buildPath" }
& $cmakePath --build $buildPath --config Debug 2>&1
if ($LASTEXITCODE -ne 0) { throw "UI transition probe build failed: $buildPath" }

$executable = Join-Path $buildPath 'u5_ui_transition_probe.exe'
if (-not (Test-Path -LiteralPath $executable -PathType Leaf)) {
    throw "UI transition probe executable is missing: $executable"
}
& $executable 2>&1
if ($LASTEXITCODE -ne 0) { throw "UI transition probe execution failed: $executable" }

$evidence = [ordered]@{
    schemaVersion = 1
    lane = 'u5'
    runId = $RunId
    renderer = 'lvgl-headless-transition-probe'
    resolution = [ordered]@{ width = 320; height = 240 }
    drawBuffer = [ordered]@{ lines = 100; rgb565Bytes = 64000 }
    coverage = @(
        'every circular menu right/left transition',
        'settings-to-status and status-to-settings wrap',
        'rapid status-network-settings-status sequence',
        'menu-to-detail full-frame transition'
    )
    oracle = 'partial framebuffer byte equality with forced full redraw of the same semantic frame'
    limitations = @('Does not prove physical LCD electrical timing, SPI signal integrity, touch controller wiring, or panel color calibration.')
}
$evidence | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath $evidencePath -Encoding utf8
Write-Output 'PASS: U5 UI transition pixel probe'
Write-Output "Evidence: $evidencePath"
