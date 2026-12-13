[CmdletBinding()]
param(
    [string]$LogPath,
    [switch]$Incremental
)
$ErrorActionPreference = 'Stop'
$integrationRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$leaseModule = Join-Path $integrationRoot 'tools\lib\workspace\WorkspaceLease.psm1'
Import-Module $leaseModule -Force
$leaseRunId = if ([string]::IsNullOrWhiteSpace($env:EMBEDDED_VERIFICATION_RUN_ID)) { 'u5-build-' + [DateTime]::UtcNow.ToString('yyyyMMddHHmmssfff') } else { $env:EMBEDDED_VERIFICATION_RUN_ID }
$leaseTaskId = if ([string]::IsNullOrWhiteSpace($env:EMBEDDED_TASK_ID)) { 'u5-direct-build' } else { $env:EMBEDDED_TASK_ID }
$lease = Enter-WorkspaceLease -Lane u5 -Resource build -TaskId $leaseTaskId -RunId $leaseRunId -LockRoot (Join-Path $integrationRoot 'artifacts\u5\locks') -FailFast
try {
if ([string]::IsNullOrWhiteSpace($LogPath)) { $LogPath = Join-Path $integrationRoot 'artifacts\u5\build\latest.log' }
New-Item -ItemType Directory -Force -Path (Split-Path -Parent $LogPath) | Out-Null
$targetRoot = Join-Path $integrationRoot 'u5\target'
$buildRoot = Join-Path $targetRoot 'artifacts\build'
$toolchain = Join-Path $targetRoot 'cmake\gcc-arm-none-eabi.cmake'
$cubeCltRoot = if ($env:STM32_CUBE_CLT_ROOT) { $env:STM32_CUBE_CLT_ROOT } elseif (Get-Command arm-none-eabi-gcc -ErrorAction SilentlyContinue) { Split-Path -Parent (Split-Path -Parent (Split-Path -Parent (Get-Command arm-none-eabi-gcc).Source)) } else { throw "Set STM32_CUBE_CLT_ROOT or add STM32CubeCLT GNU tools to PATH." }
$cmake = Join-Path $cubeCltRoot 'CMake\bin\cmake.exe'
$ninja = Join-Path $cubeCltRoot 'Ninja\bin\ninja.exe'
$armBin = Join-Path $cubeCltRoot 'GNU-tools-for-STM32\bin'
foreach ($tool in @($cmake, $ninja, (Join-Path $armBin 'arm-none-eabi-gcc.exe'), (Join-Path $armBin '..\lib\gcc\arm-none-eabi\14.3.1\cc1.exe'))) {
    if (-not (Test-Path -LiteralPath $tool -PathType Leaf)) {
        throw "STM32CubeCLT component is missing: $tool"
    }
}
$env:PATH = "$armBin;" + $env:PATH
if (-not (Test-Path -LiteralPath $toolchain -PathType Leaf)) {
    throw "STM32U5 toolchain file is missing: $toolchain"
}
if (-not $Incremental -and (Test-Path -LiteralPath $buildRoot -PathType Container)) {
    Get-ChildItem -LiteralPath $buildRoot -Force |
        Remove-Item -Recurse -Force
}
if (-not (Test-Path -LiteralPath $buildRoot -PathType Container)) {
    New-Item -ItemType Directory -Force -Path $buildRoot | Out-Null
}
& $cmake -S $targetRoot -B $buildRoot -G Ninja "-DCMAKE_MAKE_PROGRAM=$ninja" `
    "-DCMAKE_TOOLCHAIN_FILE=$toolchain" '-DCOMPANION_COTA_USB_BOARD_ONLY=OFF' `
    '-DCOMPANION_U5_USB_DESKTOP_TOF=OFF' `
    '-DCMAKE_EXPORT_COMPILE_COMMANDS=ON' '-Wno-dev' 2>&1 |
    Tee-Object -FilePath $LogPath
$code = $LASTEXITCODE
if ($code -eq 0) {
    & $cmake --build $buildRoot --config Debug 2>&1 |
        Tee-Object -FilePath $LogPath -Append
    $code = $LASTEXITCODE
}
exit $code
}
finally { Exit-WorkspaceLease -Lease $lease }
