[CmdletBinding()]
param([string]$OutputPath = 'artifacts/u5/host-tests/u5_render_attribution.exe')

$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$compiler = (Get-Command gcc -ErrorAction Stop).Source
$output = if ([IO.Path]::IsPathRooted($OutputPath)) {
    [IO.Path]::GetFullPath($OutputPath)
} else {
    [IO.Path]::GetFullPath((Join-Path $root $OutputPath))
}
$sources = @(
    (Join-Path $PSScriptRoot 'test_u5_render_attribution.c'),
    (Join-Path $root 'u5\ui\lvgl_render_attribution.c')
)
New-Item -ItemType Directory -Force -Path (Split-Path -Parent $output) | Out-Null
& $compiler -std=c11 -Wall -Wextra -Werror ("-I" + (Join-Path $root 'u5\ui')) `
    ("-I" + (Join-Path $root 'u5\app')) ("-I" + (Join-Path $root 'host')) `
    ("-I" + (Join-Path $root 'contracts')) @sources -o $output
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& $output
exit $LASTEXITCODE
