$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path -Parent $PSScriptRoot
$iocFiles = Get-ChildItem -LiteralPath $projectRoot -Filter '*.ioc' -File -Recurse
if ($iocFiles.Count -ne 1) { throw "CubeMX handoff requires exactly one .ioc file; found $($iocFiles.Count)." }
$iocText = Get-Content -LiteralPath $iocFiles[0].FullName -Raw
if ($iocText -notmatch '(?m)^Mcu\.Name=STM32') { throw "CubeMX file does not declare an STM32 MCU: $($iocFiles[0].FullName)" }
if (-not (Test-Path -LiteralPath (Join-Path $projectRoot 'Core\Src'))) { throw 'CubeMX generated Core\Src is missing.' }
if (-not ((Test-Path -LiteralPath (Join-Path $projectRoot 'CMakeLists.txt')) -or (Test-Path -LiteralPath (Join-Path $projectRoot 'Makefile')))) { throw 'CubeMX generated CMakeLists.txt or Makefile is missing.' }
Write-Host "PASS: CubeMX handoff is ready for $($iocFiles[0].Name)"
