[CmdletBinding()]
param()
$ErrorActionPreference = 'Stop'
$u5Root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$integrationRoot = [IO.Path]::GetFullPath((Join-Path $u5Root '..'))
$outputDir = Join-Path $u5Root 'target\artifacts\host-tools'
New-Item -ItemType Directory -Force -Path $outputDir | Out-Null
$gcc = (Get-Command gcc -ErrorAction Stop).Source
$output = Join-Path $outputDir 'test_u5_cota_peer_facts.exe'
$arguments = @(
    '-std=c11', '-Wall', '-Wextra', '-Wpedantic',
    '-I', (Join-Path $u5Root 'app'),
    '-I', (Join-Path $u5Root 'target'),
    '-I', (Join-Path $u5Root 'bsp'),
    '-I', (Join-Path $u5Root 'bootloader\src'),
    '-I', (Join-Path $u5Root 'bootloader\include'),
    '-I', (Join-Path $u5Root 'third_party\mcuboot-2.4.0\ext\tinycrypt\lib\include'),
    '-I', (Join-Path $integrationRoot 'contracts'),
    (Join-Path $u5Root 'tests\host\test_u5_cota_peer_facts.c'),
    (Join-Path $u5Root 'app\u5_cota_peer_facts.c'),
    '-o', $output
)
& $gcc @arguments
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& $output
exit $LASTEXITCODE
