[CmdletBinding()]
param([string]$OutputPath = 'artifacts/u5/host-tests/u5_periodic_reanchor.exe')

$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$compiler = (Get-Command clang -ErrorAction Stop).Source
$resolvedOutput = if ([IO.Path]::IsPathRooted($OutputPath)) { $OutputPath } else { Join-Path $root $OutputPath }
New-Item -ItemType Directory -Force -Path (Split-Path -Parent $resolvedOutput) | Out-Null

& $compiler -std=c11 -Wall -Wextra -Werror -Wno-unused-variable `
    "-I$(Join-Path $root 'u5\rtos')" `
    (Join-Path $PSScriptRoot 'test_u5_periodic_reanchor.c') `
    (Join-Path $root 'u5\rtos\u5_freertos_runtime.c') `
    (Join-Path $root 'u5\rtos\u5_task_model.c') `
    (Join-Path $root 'u5\rtos\u5_task_watchdog.c') `
    (Join-Path $root 'u5\rtos\u5_fatal_fault_stage.c') -o $resolvedOutput
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& $resolvedOutput
exit $LASTEXITCODE
