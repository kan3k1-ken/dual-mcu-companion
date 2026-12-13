[CmdletBinding()]
param(
    [string]$TaskSourcePath = (Join-Path $PSScriptRoot '..\components\claw_core\src\claw_task.c')
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

if (-not (Test-Path -LiteralPath $TaskSourcePath -PathType Leaf)) {
    throw "ESP-Claw task source was not found: $TaskSourcePath"
}

$source = Get-Content -LiteralPath $TaskSourcePath -Raw
$requiredOverrides = @(
    @{ Name = 'event_router'; StackSize = '8 * 1024'; Priority = '5' },
    @{ Name = 'claw_core_agent_0'; StackSize = '16 * 1024'; Priority = '5' },
    @{ Name = 'claw_mem_extract'; StackSize = '6 * 1024'; Priority = '5' }
    @{ Name = 'cap_lua_async'; StackSize = '12 * 1024'; Priority = '4' }
)

foreach ($override in $requiredOverrides) {
    $name = [regex]::Escape($override.Name)
    $stackSize = [regex]::Escape($override.StackSize)
    $priority = [regex]::Escape($override.Priority)
    $pattern = ('(?s)\{{\s*\.name\s*=\s*"{0}"\s*,\s*\.stack_size\s*=\s*{1}\s*,\s*' +
        '\.priority\s*=\s*{2}\s*,\s*\.core_id\s*=\s*tskNO_AFFINITY\s*,\s*' +
        '\.stack_policy\s*=\s*CLAW_TASK_STACK_INTERNAL_ONLY\s*,?\s*\}}') -f
        $name, $stackSize, $priority
    if ($source -notmatch $pattern) {
        throw "Missing Flash-safe internal task override for $($override.Name)."
    }
}

$overrideNames = [regex]::Matches(
    $source,
    '(?s)\.name\s*=\s*"([^"]+)".*?\.stack_policy\s*=\s*CLAW_TASK_STACK_INTERNAL_ONLY') |
    ForEach-Object { $_.Groups[1].Value }
$unexpected = @($overrideNames | Where-Object { $_ -notin $requiredOverrides.Name })
if ($unexpected.Count -ne 0) {
    throw "Unexpected task converted to internal-only memory: $($unexpected -join ', ')."
}

Write-Output 'PASS: ESP-Claw Flash-backed session, memory and Lua paths run only on the four declared internal task stacks.'
