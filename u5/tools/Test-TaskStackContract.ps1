[CmdletBinding()]
param([string]$LogPath)

$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$headerPath = Join-Path $root 'u5\rtos\u5_task_model.h'
$contractPath = Join-Path $root '.codex\workspaces\u5\resource-contract.json'
$header = Get-Content -Raw -LiteralPath $headerPath
$contract = Get-Content -Raw -LiteralPath $contractPath | ConvertFrom-Json
$failures = [Collections.Generic.List[string]]::new()

function Require-Contract([bool]$Condition, [string]$Message) {
    if (-not $Condition) { $failures.Add($Message) }
}

$runtime = @($contract.tasks | Where-Object id -eq 'u5-runtime')
$ui = @($contract.tasks | Where-Object id -eq 'u5-ui')
$persistence = @($contract.tasks | Where-Object id -eq 'u5-persistence')
$runtimeStackMetric = @($contract.metrics | Where-Object id -eq 'task.u5-runtime.stack.min-free')
$uiStackMetric = @($contract.metrics | Where-Object id -eq 'task.u5-ui.stack.min-free')
$persistenceStackMetric = @($contract.metrics | Where-Object id -eq 'task.u5-persistence.stack.min-free')
$deadlineMetric = @($contract.metrics | Where-Object id -eq 'scheduler.deadline-misses')
$watchdogMetric = @($contract.metrics | Where-Object id -eq 'scheduler.watchdog-starvations')

Require-Contract ($header -match '#define\s+COMPANION_U5_RUNTIME_STACK_WORDS\s+2048U') `
    'Runtime task must retain its measured 8192-byte static stack.'
Require-Contract ($header -match '#define\s+COMPANION_U5_UI_STACK_WORDS\s+2560U') `
    'UI task must provide a 10240-byte static stack for at least 2048 bytes measured headroom.'
Require-Contract ($header -match '#define\s+COMPANION_U5_PERSISTENCE_STACK_WORDS\s+2048U') `
    'Persistence task must retain its 8192-byte static stack.'
Require-Contract ($runtime.Count -eq 1 -and $runtime[0].stack.allocatedBytes -eq 8192 -and `
        $runtime[0].stack.sourceValue -eq 2048 -and $runtime[0].stack.runtimeMinFreeBytes -eq 4096 -and `
        $runtime[0].scheduling.deadlineMs -eq 20) `
    'Runtime resource contract does not enforce its static stack, headroom and deadline.'
Require-Contract ($ui.Count -eq 1 -and $ui[0].stack.allocatedBytes -eq 10240 -and `
        $ui[0].stack.sourceValue -eq 2560 -and $ui[0].stack.runtimeMinFreeBytes -eq 2048 -and `
        $ui[0].scheduling.deadlineMs -eq 10) `
    'UI resource contract does not match the enlarged static stack, headroom and deadline.'
Require-Contract ($persistence.Count -eq 1 -and $persistence[0].stack.allocatedBytes -eq 8192 -and `
        $persistence[0].stack.sourceValue -eq 2048 -and `
        $persistence[0].stack.runtimeMinFreeBytes -eq 2048) `
    'Persistence resource contract does not enforce its static stack and headroom.'
Require-Contract ($runtimeStackMetric.Count -eq 1 -and $runtimeStackMetric[0].mode -eq 'enforced' -and `
        $runtimeStackMetric[0].threshold -eq 4096) `
    'Runtime minimum-free stack metric is not enforced at 4096 bytes.'
Require-Contract ($uiStackMetric.Count -eq 1 -and $uiStackMetric[0].mode -eq 'enforced' -and `
        $uiStackMetric[0].threshold -eq 2048) `
    'UI minimum-free stack metric is not enforced at 2048 bytes.'
Require-Contract ($persistenceStackMetric.Count -eq 1 -and `
        $persistenceStackMetric[0].mode -eq 'enforced' -and `
        $persistenceStackMetric[0].threshold -eq 2048) `
    'Persistence minimum-free stack metric is not enforced at 2048 bytes.'
Require-Contract ($deadlineMetric.Count -eq 1 -and $deadlineMetric[0].mode -eq 'enforced' -and `
        $deadlineMetric[0].threshold -eq 512) `
    'The required 60000-ms mixed-load scenario must enforce at most 512 deadline misses.'
Require-Contract ($watchdogMetric.Count -eq 1 -and $watchdogMetric[0].mode -eq 'enforced' -and `
        $watchdogMetric[0].threshold -eq 0) `
    'The required mixed-load scenario must retain zero watchdog starvation.'

$output = if ($failures.Count -eq 0) {
    'Task stack and scheduler resource contract: PASS'
} else {
    @('Task stack and scheduler resource contract: FAIL') + @($failures | ForEach-Object { '- ' + $_ })
}
if (-not [string]::IsNullOrWhiteSpace($LogPath)) {
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $LogPath) | Out-Null
    $output | Set-Content -Encoding utf8 -LiteralPath $LogPath
}
$output | Write-Output
if ($failures.Count -ne 0) { exit 1 }
