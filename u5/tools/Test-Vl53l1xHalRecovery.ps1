[CmdletBinding()]
param([string]$OutputPath = 'artifacts/u5/host-tests/u5_vl53l1x_hal_recovery.exe')

$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$compiler = (Get-Command gcc -ErrorAction Stop).Source
$output = if ([IO.Path]::IsPathRooted($OutputPath)) {
    [IO.Path]::GetFullPath($OutputPath)
} else {
    [IO.Path]::GetFullPath((Join-Path $root $OutputPath))
}
New-Item -ItemType Directory -Force -Path (Split-Path -Parent $output) | Out-Null
& $compiler -std=c11 -Wall -Wextra -Werror `
    ("-I" + (Join-Path $PSScriptRoot 'fakes\vl53l1x_hal')) `
    ("-I" + (Join-Path $root 'u5\target')) `
    ("-I" + (Join-Path $root 'u5\bsp')) `
    ("-I" + (Join-Path $root 'u5\app')) `
    (Join-Path $PSScriptRoot 'test_u5_vl53l1x_hal_recovery.c') `
    (Join-Path $root 'u5\target\u5_vl53l1x_hal_backend.c') -o $output
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& $output
exit $LASTEXITCODE
