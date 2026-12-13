[CmdletBinding()]
param([string]$OutputPath = 'artifacts/u5/host-tests/u5_mpu6050_sampling.exe')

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
    ("-I" + (Join-Path $root 'u5\bsp')) `
    ("-I" + (Join-Path $root 'contracts')) `
    (Join-Path $PSScriptRoot 'test_u5_mpu6050_sampling.c') `
    (Join-Path $root 'u5\bsp\u5_mpu6050_motion_adapter.c') `
    (Join-Path $root 'contracts\companion_contracts.c') -o $output
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& $output
exit $LASTEXITCODE
