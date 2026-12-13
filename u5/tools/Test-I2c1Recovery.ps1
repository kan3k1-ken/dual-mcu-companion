[CmdletBinding()]
param([string]$OutputPath = 'artifacts/u5/host-tests/u5_i2c1_recovery.exe')

$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\\..'))
$compiler = (Get-Command gcc -ErrorAction Stop).Source
$output = if ([IO.Path]::IsPathRooted($OutputPath)) {
    [IO.Path]::GetFullPath($OutputPath)
} else {
    [IO.Path]::GetFullPath((Join-Path $root $OutputPath))
}
New-Item -ItemType Directory -Force -Path (Split-Path -Parent $output) | Out-Null
& $compiler -std=c11 -Wall -Wextra -Werror ("-I" + (Join-Path $root 'u5\\bsp')) `
    (Join-Path $PSScriptRoot 'test_u5_i2c1_recovery.c') `
    (Join-Path $root 'u5\\bsp\\u5_i2c1_recovery.c') -o $output
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& $output
exit $LASTEXITCODE
