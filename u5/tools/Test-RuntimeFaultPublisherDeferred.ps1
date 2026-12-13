[CmdletBinding()]
param([string]$OutputPath = 'artifacts/u5/host-tests/u5_runtime_fault_publisher_deferred.exe')

$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$compiler = (Get-Command gcc -ErrorAction Stop).Source
$output = if ([IO.Path]::IsPathRooted($OutputPath)) {
    [IO.Path]::GetFullPath($OutputPath)
} else {
    [IO.Path]::GetFullPath((Join-Path $root $OutputPath))
}
$sources = @(
    (Join-Path $PSScriptRoot 'test_u5_runtime_fault_publisher_deferred.c'),
    (Join-Path $root 'u5\app\u5_runtime_fault_publisher.c'),
    (Join-Path $root 'u5\app\u5_fault_log.c'),
    (Join-Path $root 'u5\app\u5_fault_log_storage.c')
)
New-Item -ItemType Directory -Force -Path (Split-Path -Parent $output) | Out-Null
& $compiler -std=c11 -Wall -Wextra -Werror ("-I" + (Join-Path $root 'u5\app')) @sources -o $output
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& $output
exit $LASTEXITCODE
